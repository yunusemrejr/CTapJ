/* server.c - HTTP server: static files from public/ and a JSON API under /api/.
 *
 * GET    /api/health                      is the server up?
@@if auth
 * GET    /api/me                          the signed-in user
 * POST   /api/signup, /api/login, /api/logout
@@end
@@if data
 * GET    /api/c/<collection>              list: ?q= &page= &size= &parent=
 * POST   /api/c/<collection>              create
 * GET    /api/c/<collection>/<id>         read   (PUT changes, DELETE deletes)
@@end
@@if tools
 * POST   /api/tools/<ability>             run a function from core.c
@@end
 *
 * One thread per request. Everything that touches shared data runs under one lock. */
#ifndef _WIN32
#define _GNU_SOURCE
#else
#define _CRT_RAND_S
#endif
@@if tools
#include "core.h"
@@end
#include "json.h"
@@if data
#include "store.h"
@@end

#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET Socket;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int Socket;
#define INVALID_SOCKET (-1)
#define closesocket close
#endif

enum { MAX_HEAD = 65536, MAX_BODY = 2000000 };

typedef struct {
    char method[8], *path, *query, *head;                /* path is decoded; head is the raw header block */
    Json *body;
    char address[64];
} Request;
typedef struct {
    int status;
    const char *type, *cache;
    char *body, cookie[512];
    size_t size;
} Response;

/* ---- answers -------------------------------------------------------------------------------------- */
static void answer(Response *r, int status, Json *data) {  /* takes ownership of data */
    Buf b = {0};
    json_write(&b, data, 0, 0);
    json_free(data);
    free(r->body);
    r->status = status;
    r->type = "application/json; charset=utf-8";
    r->cache = "no-store";
    r->size = b.n;
    r->body = buf_take(&b);
}
/* Reports an error the visitor should see. Returns false so callers can write: return problem(...); */
static bool problem(Response *r, int status, const char *format, ...) {
    char text[1200];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    Json *j = json_new(JSON_OBJECT, NULL);
    json_put(j, "error", json_new(JSON_STRING, text));
    answer(r, status, j);
    return false;
}
/* A header value, copied and without outer white space. "" when missing. */
static char *header(const Request *q, const char *name) {
    size_t n = strlen(name);
    for (const char *line = strchr(q->head, '\n'); line; line = strchr(line, '\n')) {
        line++;
        if (!strncmp(line, "\r", 1) || !*line) break;
        char *key = dup_part(line, strcspn(line, ":\r\n"));
        bool hit = strlen(key) == n && !compare_nocase(key, name);
        free(key);
        if (!hit) continue;
        char *raw = dup_part(line + n + 1, strcspn(line + n + 1, "\r\n")), *value = trimmed(raw);
        free(raw);
        return value;
    }
    return dup_text("");
}
/* Decodes %41 and, inside queries, + in place. False when the encoding is broken. */
static bool decode(char *s, bool plus) {
    char *out = s;
    for (; *s; s++) {
        unsigned v;
        if (*s == '%') {
            if (sscanf(s + 1, "%2x", &v) != 1 || !v) return false;
            *out++ = (char)v;
            s += 2;
        } else *out++ = *s == '+' && plus ? ' ' : *s;
    }
    *out = 0;
    return true;
}
@@if data
static char *query_value(const Request *q, const char *name) {
    size_t n = strlen(name);
    for (const char *p = q->query; p && *p; p += *p == '&') {
        size_t len = strcspn(p, "&");
        if (len > n && !strncmp(p, name, n) && p[n] == '=') {
            char *v = dup_part(p + n + 1, len - n - 1);
            if (!decode(v, true)) *v = 0;
            return v;
        }
        p += len;
    }
    return dup_text("");
}
static void random_id(char *out, size_t bytes) {          /* writes 2 * bytes hex digits and a NUL */
    static const char digits[] = "0123456789abcdef";
    unsigned char raw[64] = {0};
#ifdef _WIN32
    for (size_t i = 0; i < bytes; i++) { unsigned v; if (rand_s(&v)) abort(); raw[i] = (unsigned char)v; }
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(raw, 1, bytes, f) != bytes) abort();     /* never continue with guessable ids */
    fclose(f);
#endif
    for (size_t i = 0; i < bytes; i++) { out[2 * i] = digits[raw[i] >> 4]; out[2 * i + 1] = digits[raw[i] & 15]; }
    out[2 * bytes] = 0;
}
static Json *number(long long n) {
    char text[32];
    snprintf(text, sizeof text, "%lld", n);
    return json_new(JSON_NUMBER, text);
}
/* Takes the first record out of a result list. NULL when there is none. */
static Json *first(Json *rows) {
    Json *r = rows ? rows->child : NULL;
    if (r) { rows->child = r->next; r->next = NULL; }
    json_free(rows);
    return r;
}
@@end
@@if data
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
@@end
@@if auth

/* ---- accounts --------------------------------------------------------------------------------------- */
enum { WEEK = 7 * 24 * 3600 };
static char secret[80];
static struct { char address[64]; time_t at; } attempts[512];  /* failed logins, oldest overwritten first */
static unsigned next_attempt;

/* Signs session cookies. Created on first start and kept in data/secret.key. */
static bool load_secret(void) {
    char *text = read_file(data_file("secret.key"), NULL);
    if (text) { snprintf(secret, sizeof secret, "%s", text); free(text); return true; }
    random_id(secret, 32);
    bool ok = write_file(data_file("secret.key"), secret, strlen(secret));
#ifndef _WIN32
    chmod(data_file("secret.key"), 0600);
#endif
    return ok;
}
static bool same(const char *a, const char *b) {              /* takes equally long wherever the texts differ */
    size_t n = strlen(a);
    unsigned char diff = 0;
    if (n != strlen(b)) return false;
    for (size_t i = 0; i < n; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return !diff;
}
static void sign(const char *body, char out[65]) {
    uint8_t mac[32];
    hmac_sha256(secret, body, mac);
    to_hex(mac, 32, out);
}
static void hash_password(const char *password, const char *salt, char out[140]) {
    uint8_t key[32];
    char hex[65];
    pbkdf2_sha256(password, salt, 600000, key);
    to_hex(key, 32, hex);
    snprintf(out, 140, "%.64s$%s", salt, hex);
}
static void session_cookie(Response *r, const char *id) {     /* id NULL ends the session */
    char body[128] = "", mac[65] = "";
    if (id) { snprintf(body, sizeof body, "%s.%lld", id, (long long)time(NULL) + WEEK); sign(body, mac); }
    snprintf(r->cookie, sizeof r->cookie, "sid=%s%s%s; Max-Age=%d; Path=/; HttpOnly; SameSite=Lax%s", body, id ? "." : "", mac, id ? WEEK : 0, strcmp(config("cookie_secure", ""), "true") ? "" : "; Secure");
}
/* The signed-in user as a new object, or NULL. */
static Json *user_of(const Request *q) {
    char *cookies = header(q, "Cookie"), *c = cookies, mac[65];
    Json *user = NULL;
    while (c && strncmp(c, "sid=", 4)) { c = strchr(c, ';'); if (c) c += 1 + strspn(c + 1, " "); }
    if (c) {
        c += 4;
        c[strcspn(c, "; ")] = 0;
        char *mark = strrchr(c, '.'), *until = strchr(c, '.');
        if (mark && until && until < mark) {
            *mark++ = 0;
            sign(c, mac);
            if (same(mac, mark) && strtoll(until + 1, NULL, 10) > (long long)time(NULL)) {
                *until = 0;
                pthread_mutex_lock(&lock);
                user = first(store_find("users", "id", c, NULL, NULL, NULL, 1, 0, NULL));
                pthread_mutex_unlock(&lock);
            }
        }
    }
    free(cookies);
    return user;
}
static Json *public_user(const Json *u) {
    static const char *const keys[] = {"id", "name", "email", "role"};
    if (!u) return json_new(JSON_NULL, NULL);
    Json *out = json_new(JSON_OBJECT, NULL);
    for (int i = 0; i < 4; i++) json_put(out, keys[i], json_new(JSON_STRING, json_text(u, keys[i])));
    return out;
}
static bool answer_user(Response *r, const Json *user) {
    Json *out = json_new(JSON_OBJECT, NULL);
    json_put(out, "user", public_user(user));
    answer(r, 200, out);
    return true;
}
static char *email_of(const Json *v) {
    char *email = trimmed(json_text(v, "email"));
    for (char *c = email; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;
    return email;
}
static bool signup(const Json *v, Response *r) {
    char *name = trimmed(json_text(v, "name")), *email = email_of(v), id[25], salt[33], hash[140];
    const char *password = json_text(v, "password");
    bool ok = false;
    long same_email = 0, users = 0;
    if (!*name || strlen(name) > 80 || strlen(email) > 200 || !strchr(email, '@')) problem(r, 400, "Enter your name and a valid email address.");
    else if (utf8_length(password) < 8) problem(r, 400, "Use a password with at least 8 characters.");
    else {
        random_id(id, 12);
        random_id(salt, 16);
        hash_password(password, salt, hash);
        pthread_mutex_lock(&lock);
        json_free(store_find("users", "email", email, NULL, NULL, NULL, 1, 0, &same_email));
        json_free(store_find("users", NULL, NULL, NULL, NULL, NULL, 1, 0, &users));
        if (same_email) problem(r, 409, "This email address is already registered.");
        else {
            Json *u = json_new(JSON_OBJECT, NULL);
            json_put(u, "id", json_new(JSON_STRING, id));
            json_put(u, "name", json_new(JSON_STRING, name));
            json_put(u, "email", json_new(JSON_STRING, email));
            json_put(u, "password", json_new(JSON_STRING, hash));
            json_put(u, "role", json_new(JSON_STRING, users ? "user" : "admin"));    /* the first account runs the site */
            json_put(u, "created_at", number(time(NULL)));
            ok = store_insert("users", u);
            if (ok) { session_cookie(r, id); answer_user(r, u); } else problem(r, 500, "Something went wrong on the server.");
            json_free(u);
        }
        pthread_mutex_unlock(&lock);
    }
    free(name);
    free(email);
    return ok;
}
static bool login(const Json *v, const char *address, Response *r) {
    int recent = 0;
    char *email = email_of(v), stored[140] = "x$x", salt[65], hash[140];     /* unknown accounts take just as long to answer */
    pthread_mutex_lock(&lock);
    for (size_t i = 0; i < sizeof attempts / sizeof *attempts; i++) recent += attempts[i].at > time(NULL) - 900 && !strcmp(attempts[i].address, address);
    Json *u = first(store_find("users", "email", email, NULL, NULL, NULL, 1, 0, NULL));
    pthread_mutex_unlock(&lock);
    free(email);
    if (recent >= 10) { json_free(u); return problem(r, 429, "Too many attempts. Try again in a few minutes."); }
    if (u) snprintf(stored, sizeof stored, "%s", json_text(u, "password"));
    snprintf(salt, sizeof salt, "%.*s", (int)strcspn(stored, "$"), stored);
    hash_password(json_text(v, "password"), salt, hash);
    if (!same(hash, stored) || !u) {
        pthread_mutex_lock(&lock);
        snprintf(attempts[next_attempt % 512].address, 64, "%s", address);
        attempts[next_attempt++ % 512].at = time(NULL);
        pthread_mutex_unlock(&lock);
        json_free(u);
        return problem(r, 401, "Email or password is not correct.");
    }
    session_cookie(r, json_text(u, "id"));
    answer_user(r, u);
    json_free(u);
    return true;
}
@@end
@@if data

/* ---- records ------------------------------------------------------------------------------------------- */
static bool is_admin(const Json *user) { return user && !strcmp(json_text(user, "role"), "admin"); }
static bool allowed(const char *rule, const Json *user, const Json *record) {
    if (!strcmp(rule, "public") || is_admin(user)) return true;
    if (!strcmp(rule, "owner")) return user && (!record || !strcmp(json_text(record, "user_id"), json_text(user, "id")));
    return !strcmp(rule, "user") && user;
}
/* Returns a record the user may read, or NULL with the answer already written. A child is only
 * as visible as its parent. */
static Json *fetch(const Collection *c, const char *id, const Json *user, Response *r) {
    Json *record = first(store_find(c->name, "id", id, NULL, NULL, NULL, 1, 0, NULL));
    const Collection *up = collection(c->parent);
    bool ok = record && allowed(c->read, user, record);
    if (!ok) problem(r, 404, "This record does not exist or is private.");
    else if (up && *json_text(record, "parent_id")) {
        Json *parent = fetch(up, json_text(record, "parent_id"), user, r);
        ok = parent != NULL;
        json_free(parent);
    }
    if (ok) return record;
    json_free(record);
    return NULL;
}
/* Copies known fields into out, checks required ones and converts types. */
static bool clean(const Collection *c, const Json *v, Json *out, Response *r) {
    for (const Field *f = c->fields; f->name; f++) {
        const char *raw = json_text(v, f->name);
        char *value = trimmed(raw), *label = replace_all(f->name, "_", " ", NULL);
        bool ok = true;
        if (!strcmp(f->type, "bool")) json_put(out, f->name, json_new(!strcmp(value, "true") || !strcmp(value, "yes") || !strcmp(value, "1") ? JSON_TRUE : JSON_FALSE, NULL));
        else if (!*value && f->required) ok = problem(r, 400, "Fill in: %s.", label);
        else if (!strcmp(f->type, "number")) {
            if (!*value) json_put(out, f->name, json_new(JSON_NULL, NULL));
            else if (json_is_number(value)) json_put(out, f->name, json_new(JSON_NUMBER, value));
            else ok = problem(r, 400, "This must be a number: %s.", label);
        } else if (!strcmp(f->type, "email") && *value && !strchr(value, '@')) ok = problem(r, 400, "Enter a valid email address.");
        else {
            char *text = dup_part(*value ? raw : "", *value ? utf8_prefix(raw, strcmp(f->type, "long") ? 500 : 100000) : 0);
            json_put(out, f->name, json_new(JSON_STRING, text));
            free(text);
        }
        free(value);
        free(label);
        if (!ok) return false;
    }
    return true;
}
static long within(const char *text, long fallback, long low, long high) {
    long n = *text ? strtol(text, NULL, 10) : fallback;
    return n < low ? low : n > high ? high : n;
}
static bool list_records(const Request *q, const Collection *c, const Json *user, Response *r) {
    char *parent = query_value(q, "parent"), *search = query_value(q, "q"), *size_text = query_value(q, "size"), *page_text = query_value(q, "page");
    const Collection *up = collection(c->parent);
    bool ok = allowed(c->read, user, NULL) || problem(r, user ? 403 : 401, "Log in with an account that may see this.");
    if (ok && *parent && up) { Json *p = fetch(up, parent, user, r); ok = p != NULL; json_free(p); }
    if (ok && !*parent && up && strcmp(up->read, "public") && !is_admin(user)) ok = problem(r, 400, "Name the parent record.");
    if (ok) {
        long size = within(size_text, 20, 1, 100), page = within(page_text, 1, 1, 1000000), total = 0;
        bool own = !strcmp(c->read, "owner") && !is_admin(user);
        Json *items = store_find(c->name, own ? "user_id" : NULL, own ? json_text(user, "id") : NULL, *parent ? "parent_id" : NULL, parent, search, size, (page - 1) * size, &total);
        if (items) {
            Json *out = json_new(JSON_OBJECT, NULL);
            json_put(out, "items", items);
            json_put(out, "total", number(total));
            json_put(out, "page", number(page));
            json_put(out, "size", number(size));
            answer(r, 200, out);
        } else ok = problem(r, 500, "Something went wrong on the server.");
    }
    free(parent); free(search); free(size_text); free(page_text);
    return ok;
}
static bool create_record(const Request *q, const Collection *c, const Json *user, Response *r) {
    const Collection *up = collection(c->parent);
    const char *parent = up ? json_text(q->body, "parent_id") : "";
    if (!allowed(c->create, user, NULL)) return problem(r, user ? 403 : 401, "Log in with an account that may add this.");
    if (up) { Json *p = fetch(up, parent, user, r); if (!p) return false; json_free(p); }
    char id[25];
    random_id(id, 12);
    Json *record = json_new(JSON_OBJECT, NULL);
    json_put(record, "id", json_new(JSON_STRING, id));
    json_put(record, "parent_id", json_new(JSON_STRING, parent));
    json_put(record, "user_id", json_new(JSON_STRING, json_text(user, "id")));
    json_put(record, "author", json_new(JSON_STRING, json_text(user, "name")));
    json_put(record, "created_at", number(time(NULL)));
    if (!clean(c, q->body, record, r)) { json_free(record); return false; }
    if (!store_insert(c->name, record)) { json_free(record); return problem(r, 500, "Something went wrong on the server."); }
    answer(r, 201, record);
    return true;
}
static bool records(const Request *q, const char *name, const char *id, const Json *user, Response *r) {
    const Collection *c = collection(name);
    if (!c) return problem(r, 404, "Unknown collection.");
    if (!*id && !strcmp(q->method, "GET")) return list_records(q, c, user, r);
    if (!*id && !strcmp(q->method, "POST")) return create_record(q, c, user, r);
    Json *record = fetch(c, id, user, r);
    if (!record) return false;
    if (!strcmp(q->method, "GET")) { answer(r, 200, record); return true; }
    bool ok = true;
@@if auth
    const char *owner = json_text(record, "user_id");
    if (!is_admin(user) && !(user && *owner && !strcmp(owner, json_text(user, "id")))) ok = problem(r, user ? 403 : 401, "Only the author or an administrator can change this.");
@@elif !local
    ok = problem(r, 403, "Records cannot be changed here: this site has no accounts.");
@@end
    if (ok && !strcmp(q->method, "PUT")) {
        Json *merged = json_copy(record), *values = json_new(JSON_OBJECT, NULL);
        for (const Json *v = q->body->child; v; v = v->next) json_put(merged, v->key, json_copy(v));
        ok = clean(c, merged, values, r);
        if (ok && !store_update(c->name, id, values)) ok = problem(r, 500, "Something went wrong on the server.");
        for (const Json *v = values->child; v && ok; v = v->next) json_put(record, v->key, json_copy(v));
        json_free(merged);
        json_free(values);
        if (ok) { answer(r, 200, record); return true; }
    } else if (ok && !strcmp(q->method, "DELETE")) {
        store_delete(c->name, id);
        Json *out = json_new(JSON_OBJECT, NULL);
        json_put(out, "ok", json_new(JSON_TRUE, NULL));
        answer(r, 200, out);
    } else if (ok) ok = problem(r, 405, "Method not allowed.");
    json_free(record);
    return ok;
}
@@end

/* ---- HTTP ------------------------------------------------------------------------------------------------- */
static bool static_file(const char *path, Response *r) {
    static const char *const types[][2] = {{"html", "text/html; charset=utf-8"}, {"css", "text/css; charset=utf-8"}, {"js", "text/javascript; charset=utf-8"}, {"json", "application/json"}, {"webmanifest", "application/manifest+json"}, {"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"svg", "image/svg+xml"}, {"bmp", "image/bmp"}, {"ico", "image/x-icon"}, {"txt", "text/plain; charset=utf-8"}};
    char file[3000];
    const char *last = strrchr(path, '/') + 1;
    snprintf(file, sizeof file, "public%s%s", path, !*last ? "index.html" : strchr(last, '.') ? "" : ".html");
    struct stat st;
    r->status = 200;
    if (stat(project_file(file), &st) != 0 || (st.st_mode & S_IFMT) != S_IFREG) { r->status = 404; snprintf(file, sizeof file, "public/404.html"); }
    r->body = read_file(project_file(file), &r->size);
    r->type = "application/octet-stream";
    r->cache = "no-cache";
    const char *dot = strrchr(file, '.');
    for (size_t i = 0; dot && i < sizeof types / sizeof *types; i++) if (!compare_nocase(dot + 1, types[i][0])) r->type = types[i][1];
    return r->body || problem(r, 404, "Not found.");
}
static bool api(Request *q, Response *r) {
    char area[32] = "", name[64] = "", id[64] = "";
    sscanf(q->path, "/api/%31[^/]/%63[^/]/%63[^/]", area, name, id);
    bool post = !strcmp(q->method, "POST"), ok = false;
    (void)post;
    if (!strcmp(area, "health")) {
        Json *out = json_new(JSON_OBJECT, NULL);
        json_put(out, "ok", json_new(JSON_TRUE, NULL));
        json_put(out, "name", json_new(JSON_STRING, APP_NAME));
        json_put(out, "version", json_new(JSON_STRING, APP_VERSION));
        answer(r, 200, out);
        return true;
    }
@@if auth
    Json *user = user_of(q);
    if (!strcmp(area, "me")) ok = answer_user(r, user);
    else if (!strcmp(area, "signup") && post) ok = signup(q->body, r);
    else if (!strcmp(area, "login") && post) ok = login(q->body, q->address, r);
    else if (!strcmp(area, "logout") && post) { Json *out = json_new(JSON_OBJECT, NULL); json_put(out, "ok", json_new(JSON_TRUE, NULL)); answer(r, 200, out); session_cookie(r, NULL); ok = true; }
    else
@@elif data
    Json *user = NULL;
@@end
@@if data
    if (!strcmp(area, "c")) {
        pthread_mutex_lock(&lock);
        ok = records(q, name, id, user, r);
        pthread_mutex_unlock(&lock);
    } else
@@end
@@if tools
    if (!strcmp(area, "tools") && post) {
        Args args = {0};
        char *error = NULL;
        for (const Json *v = q->body->child; v; v = v->next) args_set(&args, v->key, json_text(q->body, v->key));
        char *text = run(name, &args, &error);
        if (text) { Json *out = json_new(JSON_OBJECT, NULL); json_put(out, "output", json_new(JSON_STRING, text)); answer(r, 200, out); ok = true; }
        else problem(r, 400, "%s", error ? error : "This did not work.");
        free(text);
        free(error);
        args_free(&args);
    } else
@@end
    problem(r, 404, "Not found.");
@@if data
    json_free(user);
@@end
    return ok;
}
static bool handle(Request *q, const char *body, Response *r) {
@@if local
    /* Only this computer may talk to the app, whatever name it was reached by. */
    char *host = header(q, "Host");
    host[strcspn(host, ":")] = 0;
    bool here = !strcmp(host, "127.0.0.1") || !strcmp(host, "localhost");
    free(host);
    if (!here) return problem(r, 403, "This app only answers on this computer.");
@@end
    if (!decode(q->path, false) || *q->path != '/' || strchr(q->path, '\\') || strstr(q->path, "/..") || strlen(q->path) > 2000) return problem(r, 400, "Bad address.");
    bool get = !strcmp(q->method, "GET");
    if (!starts_with(q->path, "/api/")) return get ? static_file(q->path, r) : problem(r, 405, "Method not allowed.");
    if (!get) {
        /* Browsers cannot send this type across sites without asking first: it stops CSRF. */
        char *type = header(q, "Content-Type");
        bool json = starts_with(type, "application/json");
        free(type);
        if (!json) return problem(r, 415, "Send JSON.");
        q->body = json_parse(*body ? body : "{}", NULL);
        if (!q->body) return problem(r, 400, "The JSON is not valid.");
        if (q->body->type != JSON_OBJECT) return problem(r, 400, "Expected a JSON object.");
    }
    return api(q, r);
}
static void send_all(Socket s, const char *data, size_t n) {
    while (n) {
        int part = (int)send(s, data, n > 1 << 20 ? 1 << 20 : n, 0);
        if (part <= 0) return;
        data += part;
        n -= (size_t)part;
    }
}
static bool receive(Socket s, Buf *in) {
    char part[16384];
    int n = (int)recv(s, part, sizeof part, 0);
    if (n > 0) buf_add(in, part, (size_t)n);
    return n > 0;
}
static void *serve_one(void *argument) {
    Socket s = *(Socket *)argument;
    free(argument);
    Buf in = {0};
    Request q = {0};
    Response r = {0};
    char *end;
    while (!(end = in.p ? strstr(in.p, "\r\n\r\n") : NULL)) if (in.n > MAX_HEAD || !receive(s, &in)) goto done;
    q.head = dup_part(in.p, (size_t)(end - in.p) + 2);
    char *length = header(&q, "Content-Length");
    long body = strtol(length, NULL, 10);
    size_t start = (size_t)(end - in.p) + 4;
    free(length);
    if (body < 0 || body > MAX_BODY) problem(&r, 413, "This is too large.");
    else while (in.n < start + (size_t)body) if (!receive(s, &in)) goto done;
    {
        char target[4096] = "";
        bool head = false;
        if (sscanf(q.head, "%7s %4095s", q.method, target) != 2) goto done;
        if (!strcmp(q.method, "HEAD")) { head = true; strcpy(q.method, "GET"); }
        q.query = strchr(target, '?');
        if (q.query) *q.query++ = 0;
        q.path = target;
        struct sockaddr_in peer;
        socklen_t size = sizeof peer;
        if (getpeername(s, (struct sockaddr *)&peer, &size) == 0) inet_ntop(AF_INET, &peer.sin_addr, q.address, sizeof q.address);
        if (!r.status) handle(&q, in.p + start, &r);
        Buf out = {0};
        buf_printf(&out, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: %s\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: same-origin\r\nX-Frame-Options: SAMEORIGIN\r\nContent-Security-Policy: default-src 'self'; img-src 'self' data: https:; style-src 'self' 'unsafe-inline' https://fonts.googleapis.com; font-src 'self' https://fonts.gstatic.com\r\n",
            r.status, r.status < 300 ? "OK" : r.status == 404 ? "Not Found" : "Error", r.type, r.size, r.cache);
        if (*r.cookie) buf_printf(&out, "Set-Cookie: %s\r\n", r.cookie);
        buf_puts(&out, "\r\n");
        send_all(s, out.p, out.n);
        if (!head) send_all(s, r.body, r.size);
        free(out.p);
        if (!strcmp(config("log", ""), "true")) printf("%s %s %d\n", q.method, q.path, r.status);
    }
done:
    closesocket(s);
    json_free(q.body);
    free(q.head);
    free(r.body);
    free(in.p);
    return NULL;
}

int serve(void) {
    const char *host = config("host", "127.0.0.1"), *port = config("port", "@@{port}");
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    signal(SIGPIPE, SIG_IGN);                              /* a visitor who leaves early is not an error */
#endif
@@if data
    if (!store_open()) { fputs("The storage could not be opened.\n", stderr); return 1; }
@@end
@@if auth
    if (!load_secret()) { fprintf(stderr, "Cannot write %s\n", data_file("secret.key")); return 1; }
@@end
    Socket s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons((uint16_t)strtol(port, NULL, 10))};
    inet_pton(AF_INET, !strcmp(host, "localhost") ? "127.0.0.1" : host, &at.sin_addr);
#ifndef _WIN32
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    if (bind(s, (struct sockaddr *)&at, sizeof at) != 0 || listen(s, 128) != 0) { fprintf(stderr, "Cannot use port %s. Change it in @@{cfg.file}.\n", port); return 1; }
    char url[256];
    snprintf(url, sizeof url, "http://%s:%s", !strcmp(host, "0.0.0.0") ? "127.0.0.1" : host, port);
    printf("%s is running at %s  (stop with Ctrl+C)\n", APP_NAME, url);
    fflush(stdout);
@@if local
    if (!strcmp(config("open_window", "true"), "true")) {
        char command[400];
#ifdef _WIN32
        snprintf(command, sizeof command, "start \"\" %s", url);
#elif defined(__APPLE__)
        snprintf(command, sizeof command, "open %s", url);
#else
        snprintf(command, sizeof command, "xdg-open %s >/dev/null 2>&1 &", url);
#endif
        if (system(command) != 0) puts("Open the address above in your browser.");
    }
@@end
    for (;;) {
        Socket *c = mem(NULL, sizeof *c);
        *c = accept(s, NULL, NULL);
        pthread_t thread;
        if (*c == INVALID_SOCKET) { free(c); continue; }
#ifndef _WIN32
        struct timeval limit = {.tv_sec = 20};
        setsockopt(*c, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
#endif
        if (pthread_create(&thread, NULL, serve_one, c) == 0) pthread_detach(thread); else { closesocket(*c); free(c); }
    }
}
