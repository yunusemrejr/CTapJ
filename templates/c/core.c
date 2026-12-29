/* core.c - see core.h for the idea. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include "core.h"
@@if need.json
#include "json.h"
@@end

#include <ctype.h>
@@if need.walk
#include <dirent.h>
@@end
@@if use.csv_stats
#include <math.h>
@@end
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
@@if need.walk
#include <sys/stat.h>
@@end
@@if use.timestamp
#include <time.h>
@@end
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define popen _popen
#define pclose _pclose
#else
@@if use.port_scan || use.dns_lookup
#include <arpa/inet.h>
#include <netdb.h>
@@end
@@if use.port_scan
#include <poll.h>
#include <fcntl.h>
@@end
@@if use.port_scan || use.dns_lookup
#include <sys/socket.h>
@@end
@@if use.system_info
#include <sys/utsname.h>
@@end
#include <unistd.h>
#endif

@@if use.find_files || use.search_text || use.port_scan
enum { LIMIT = 2000 };                                   /* most lines any search returns */

@@end
/* Every ability reports problems the same way: return fail(error, "..."); */
static char *fail(char **error, const char *format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    *error = dup_text(text);
    return NULL;
}
static char *textf(const char *format, ...) {
    char text[8192];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return dup_text(text);
}
@@if need.walk || need.notes || use.hash_file

static char *home_path(const char *path) {
    const char *home = getenv("HOME") ? getenv("HOME") : getenv("USERPROFILE");
    if (path[0] == '~' && (!path[1] || path[1] == '/')) return textf("%s%s", home ? home : ".", path + 1);
    return dup_text(*path ? path : ".");
}
@@end
@@if need.walk

static const char *file_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}
static int by_text(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Collects every regular file below a folder, skipping hidden folders and links. */
static void walk(const char *dir, List *files) {
    DIR *d = opendir(dir);
    if (!d) return;
    List names = {0};
    for (struct dirent *e; (e = readdir(d));) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) list_add(&names, dup_text(e->d_name));
    closedir(d);
    qsort(names.v, names.n, sizeof *names.v, by_text);
    size_t n = strlen(dir);
    for (int folders = 0; folders < 2; folders++) for (size_t i = 0; i < names.n; i++) {
        char *path = textf(n && dir[n - 1] == '/' ? "%s%s" : "%s/%s", dir, names.v[i]);
        struct stat st;
#ifdef _WIN32
        bool ok = stat(path, &st) == 0;
#else
        bool ok = lstat(path, &st) == 0;
#endif
        if (ok && !folders && S_ISREG(st.st_mode)) { list_add(files, path); continue; }
        if (ok && folders && S_ISDIR(st.st_mode) && names.v[i][0] != '.') walk(path, files);
        free(path);
    }
    list_free(&names);
}
static bool files_in(const char *folder, List *files, char **error) {
    char *root = home_path(folder);
    struct stat st;
    bool ok = stat(root, &st) == 0 && S_ISDIR(st.st_mode);
    if (ok) walk(root, files); else fail(error, "Folder not found: %s", root);
    free(root);
    return ok;
}
@@end
@@if use.find_files || use.disk_usage

static long long size_of(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_size : 0;
}
static const char *size_text(long long n) {
    static char out[32];
    static const char *const units[] = {"KB", "MB", "GB", "TB"};
    double f = (double)n;
    int i = -1;
    while (f >= 1024 && i < 3) { f /= 1024; i++; }
    if (i < 0) snprintf(out, sizeof out, "%lld B", n); else snprintf(out, sizeof out, "%.1f %s", f, units[i]);
    return out;
}
@@end
@@if use.search_text || use.replace_in_files

/* File content, or NULL for binary files and anything unreadable. */
static char *read_text(const char *path) {
    size_t n;
    char *text = read_file(path, &n);
    if (text && strlen(text) != n) { free(text); return NULL; }        /* a NUL byte: not a text file */
    return text;
}
@@end
@@if need.csv

/* ---- tables: rows of cells, the first row is the header --------------------------------------- */
typedef struct { List *rows; size_t n; } Table;

static void table_free(Table *t) {
    for (size_t i = 0; i < t->n; i++) list_free(&t->rows[i]);
    free(t->rows);
}
/* The separator (comma, semicolon or tab) is detected from the first line. */
static bool table_read(const char *text, Table *t, char **error) {
    size_t count[3] = {0}, line = strcspn(text, "\n");
    for (size_t i = 0; i < line; i++) for (int k = 0; k < 3; k++) count[k] += text[i] == ",;\t"[k];
    char sep = count[1] > count[0] && count[1] >= count[2] ? ';' : count[2] > count[0] ? '\t' : ',';
    List row = {0};
    Buf cell = {0};
    bool quoted = false;
    *t = (Table){0};
    for (const char *c = text;; c++) {
        if (quoted && *c) {
            if (*c != '"') buf_putc(&cell, *c);
            else if (c[1] == '"') { buf_putc(&cell, '"'); c++; }
            else quoted = false;
        } else if (*c == '"' && !cell.n) quoted = true;
        else if (*c == sep) list_add(&row, buf_take(&cell));
        else if (*c == '\n' || !*c) {
            list_add(&row, buf_take(&cell));
            if (row.n > 1 || row.v[0][0]) {
                while (t->n && row.n < t->rows[0].n) list_add(&row, dup_text(""));
                t->rows = mem(t->rows, (t->n + 1) * sizeof *t->rows);
                t->rows[t->n++] = row;
                row = (List){0};
            } else list_free(&row);
            if (!*c) break;
        } else if (*c != '\r') buf_putc(&cell, *c);
    }
    if (!t->n) fail(error, "Paste a table with a header row first.");
    return t->n > 0;
}
@@end
@@if use.csv_stats || use.csv_sort
static bool number(const char *s, double *out) {
    char *end;
    if (!*s || isspace((unsigned char)*s) || strpbrk(s, "xXnN")) return false;
    *out = strtod(s, &end);
    return !*end;
}
@@end
@@if use.json_to_csv || use.csv_filter || use.csv_sort
static void write_row(Buf *b, const List *row) {
    for (size_t i = 0; i < row->n; i++) {
        if (i) buf_putc(b, ',');
        if (!strpbrk(row->v[i], "\",\r\n")) { buf_puts(b, row->v[i]); continue; }
        buf_putc(b, '"');
        for (const char *c = row->v[i]; *c; c++) { if (*c == '"') buf_putc(b, '"'); buf_putc(b, *c); }
        buf_putc(b, '"');
    }
    buf_putc(b, '\n');
}
@@end
@@if use.csv_filter || use.csv_sort
static int column(const List *head, const char *name, char **error) {
    char *want = trimmed(name);
    int found = -1;
    for (size_t i = 0; i < head->n && found < 0; i++) {
        char *h = trimmed(head->v[i]);
        if (!compare_nocase(h, want)) found = (int)i;
        free(h);
    }
    free(want);
    if (found < 0) {
        Buf b = {0};
        for (size_t i = 0; i < head->n; i++) buf_printf(&b, "%s%s", i ? ", " : "", head->v[i]);
        fail(error, "No column named '%s'. Columns: %s", name, b.p);
        free(b.p);
    }
    return found;
}
@@end
@@if use.http_request

/* ---- network -------------------------------------------------------------------------------------- */
/* Uses the curl program, which ships with Linux, macOS and Windows 10 or newer. Everything goes
 * through a private config file, so no value is ever interpreted by a shell. */
static void curl_option(Buf *b, const char *name, const char *value) {
    buf_printf(b, "%s = \"", name);
    for (; *value; value++) {
        if (*value == '"' || *value == '\\') buf_putc(b, '\\');
        if (*value == '\n') buf_puts(b, "\\n"); else if (*value != '\r') buf_putc(b, *value);
    }
    buf_puts(b, "\"\n");
}
static bool temp_file(char *path, size_t cap, const char *data) {
#ifdef _WIN32
    char dir[MAX_PATH];
    if (!GetTempPathA(sizeof dir, dir) || !GetTempFileNameA(dir, "app", 0, path)) return false;
    (void)cap;
    return write_file(path, data, strlen(data));
#else
    snprintf(path, cap, "%s/app-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    int fd = mkstemp(path);
    if (fd < 0) return false;
    bool ok = write(fd, data, strlen(data)) == (ssize_t)strlen(data);
    return close(fd) == 0 && ok;
#endif
}
static char *http_request(const Args *a, char **error) {
    char *url = strstr(arg(a, "url"), "://") ? dup_text(arg(a, "url")) : textf("https://%s", arg(a, "url"));
    const char *body = arg(a, "body");
    if (!starts_with(url, "http://") && !starts_with(url, "https://")) { free(url); return fail(error, "Only http and https addresses are supported."); }
    char body_file[512] = "", config_file[512], command[700];
    Buf c = {0};
    buf_puts(&c, "silent\nshow-error\ninclude\nmax-time = 30\nheader = \"Expect:\"\n");
    curl_option(&c, "user-agent", "@@{app.slug}/@@{app.version|json}");
    curl_option(&c, "url", url);
    free(url);
    if (!compare_nocase(arg(a, "method"), "HEAD")) buf_puts(&c, "head\n"); else curl_option(&c, "request", *arg(a, "method") ? arg(a, "method") : "GET");
    for (const char *line = arg(a, "headers"); *line;) {
        size_t n = strcspn(line, "\n");
        char *one = dup_part(line, n);
        if (strchr(one, ':')) curl_option(&c, "header", one);
        free(one);
        line += n + (line[n] == '\n');
    }
    if (*body) {
        if (!find_nocase(arg(a, "headers"), "content-type:")) curl_option(&c, "header", *body == '{' || *body == '[' ? "Content-Type: application/json" : "Content-Type: text/plain");
        temp_file(body_file, sizeof body_file, body);
        char *at = textf("@%s", body_file);
        curl_option(&c, "data-binary", at);
        free(at);
    }
    bool ready = temp_file(config_file, sizeof config_file, c.p);
    free(c.p);
    snprintf(command, sizeof command, "curl --config \"%s\" 2>&1", config_file);
    FILE *p = ready ? popen(command, "r") : NULL;
    Buf out = {0};
    char part[8192];
    for (size_t n; p && (n = fread(part, 1, sizeof part, p)) > 0;) buf_add(&out, part, n);
    int status = p ? pclose(p) : -1;
    remove(config_file);
    if (*body_file) remove(body_file);
    char *text = buf_take(&out);
    if (status != 0) { char *t = trimmed(text); fail(error, "Request failed: %s", *t ? t : "please install curl first"); free(t); free(text); return NULL; }
    char *split = strstr(text, "\r\n\r\n"), *space = strchr(text, ' ');       /* status line and headers, then the body */
    Buf b = {0};
    buf_puts(&b, "HTTP");
    for (char *h = space ? space : text; split && h < split; h++) if (*h != '\r') buf_putc(&b, *h);
    buf_printf(&b, "\n\n%s", split ? split + 4 : "");
    free(text);
    return buf_take(&b);
}
@@end
@@if use.port_scan || use.dns_lookup

static struct addrinfo *resolve(const char *host, int family, char **error) {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    char *name = trimmed(host);
    struct addrinfo hints = {.ai_family = family, .ai_socktype = SOCK_STREAM}, *found = NULL;
    if (getaddrinfo(name, NULL, &hints, &found) != 0) fail(error, "No address found for %s", name);
    free(name);
    return found;
}
@@end
@@if use.port_scan

/* True when a TCP connection succeeds within the time limit. */
static void probe(const struct sockaddr_in *base, const int *ports, bool *open, int n) {
#ifdef _WIN32
    typedef SOCKET Socket;
    WSAPOLLFD p[64];
#else
    typedef int Socket;
    struct pollfd p[64];
#endif
    for (int i = 0; i < n; i++) {
        struct sockaddr_in to = *base;
        to.sin_port = htons((uint16_t)ports[i]);
        Socket s = socket(AF_INET, SOCK_STREAM, 0);
#ifdef _WIN32
        u_long on = 1;
        ioctlsocket(s, FIONBIO, &on);
#else
        fcntl(s, F_SETFL, O_NONBLOCK);
#endif
        connect(s, (struct sockaddr *)&to, sizeof to);
        p[i].fd = s;
        p[i].events = POLLOUT;
        p[i].revents = 0;
    }
    for (int waited = 0; waited < 6; waited++) {
        int left = 0;
        for (int i = 0; i < n; i++) left += !p[i].revents;
        if (!left) break;
#ifdef _WIN32
        WSAPoll(p, (ULONG)n, 100);
#else
        poll(p, (nfds_t)n, 100);
#endif
    }
    for (int i = 0; i < n; i++) {
        int problem = 1;
        socklen_t size = sizeof problem;
        getsockopt(p[i].fd, SOL_SOCKET, SO_ERROR, (char *)&problem, &size);
        open[i] = (p[i].revents & POLLOUT) && !(p[i].revents & (POLLERR | POLLHUP)) && !problem;
#ifdef _WIN32
        closesocket(p[i].fd);
#else
        close(p[i].fd);
#endif
    }
}
static char *port_scan(const Args *a, char **error) {
    int wanted[LIMIT], n = 0, count = 0;
    for (const char *p = arg(a, "ports"); *p;) {
        char *end;
        while (*p == ' ' || *p == ',') p++;
        if (!*p) break;
        long low = strtol(p, &end, 10), high = low;
        if (end == p) return fail(error, "Not a port: %s", p);
        p = end;
        if (*p == '-') { high = strtol(p + 1, &end, 10); if (end == p + 1) return fail(error, "Not a port: %s", p); p = end; }
        for (long k = low; k <= high && n < LIMIT; k++) if (k > 0 && k < 65536) wanted[n++] = (int)k;
    }
    struct addrinfo *found = resolve(arg(a, "host"), AF_INET, error);
    if (!found) return NULL;
    struct sockaddr_in base;
    memcpy(&base, found->ai_addr, sizeof base);
    freeaddrinfo(found);
    char ip[64];
    inet_ntop(AF_INET, &base.sin_addr, ip, sizeof ip);
    Buf b = {0};
    for (int i = 0; i < n; i += 64) {
        bool open[64];
        int batch = n - i < 64 ? n - i : 64;
        probe(&base, wanted + i, open, batch);
        for (int k = 0; k < batch; k++) if (open[k]) { buf_printf(&b, "%d\topen\n", wanted[i + k]); count++; }
    }
    buf_printf(&b, "%d of %d ports open on %s (%s)", count, n, arg(a, "host"), ip);
    return buf_take(&b);
}
@@end
@@if use.dns_lookup

static char *dns_lookup(const Args *a, char **error) {
    struct addrinfo *found = resolve(arg(a, "host"), AF_UNSPEC, error);
    if (!found) return NULL;
    List out = {0};
    for (struct addrinfo *f = found; f; f = f->ai_next) {
        char ip[64] = "";
        if (f->ai_family == AF_INET) inet_ntop(AF_INET, &((struct sockaddr_in *)(void *)f->ai_addr)->sin_addr, ip, sizeof ip);
        else if (f->ai_family == AF_INET6) inet_ntop(AF_INET6, &((struct sockaddr_in6 *)(void *)f->ai_addr)->sin6_addr, ip, sizeof ip);
        bool seen = !*ip;
        for (size_t i = 0; i < out.n; i++) seen |= !strcmp(out.v[i], ip);
        if (!seen) list_add(&out, dup_text(ip));
    }
    freeaddrinfo(found);
    return list_join(&out, "\n");
}
@@end
@@if use.find_files

/* ---- files ------------------------------------------------------------------------------------------ */
static char *find_files(const Args *a, char **error) {
    List files = {0}, out = {0};
    if (!files_in(arg(a, "dir"), &files, error)) return NULL;
    for (size_t i = 0; i < files.n && out.n < LIMIT; i++) if (find_nocase(file_name(files.v[i]), arg(a, "pattern"))) list_add(&out, textf("%s\t%s", files.v[i], size_text(size_of(files.v[i]))));
    list_add(&out, textf("%zu files", out.n));
    list_free(&files);
    return list_join(&out, "\n");
}
@@end
@@if use.search_text

static char *search_text(const Args *a, char **error) {
    const char *query = arg(a, "query");
    List files = {0}, out = {0};
    if (!*query) return fail(error, "Enter the text to search for.");
    if (!files_in(arg(a, "dir"), &files, error)) return NULL;
    for (size_t i = 0; i < files.n; i++) {
        char *text = read_text(files.v[i]);
        int number = 0;
        for (char *line = text, *next; line; line = next) {
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            number++;
            if (out.n >= LIMIT || !strstr(line, query)) continue;
            char *t = trimmed(line);
            list_add(&out, textf("%s:%d: %.*s", files.v[i], number, (int)utf8_prefix(t, 200), t));
            free(t);
        }
        free(text);
    }
    list_add(&out, textf("%zu matches", out.n));
    list_free(&files);
    return list_join(&out, "\n");
}
@@end
@@if use.bulk_rename

static char *bulk_rename(const Args *a, char **error) {
    const char *find = arg(a, "find"), *replace = arg(a, "replace");
    bool apply = !strcmp(arg(a, "apply"), "yes");
    List files = {0}, out = {0};
    if (!*find || strchr(replace, '/')) return fail(error, "Enter the text to find. The new text cannot contain a slash.");
    if (!files_in(arg(a, "dir"), &files, error)) return NULL;
    int count = 0;
    for (size_t i = 0; i < files.n; i++) {
        const char *path = files.v[i], *name = file_name(path);
        if (!strstr(name, find)) continue;
        char *new_name = replace_all(name, find, replace, NULL), *target = textf("%.*s%s", (int)(name - path), path, new_name);
        struct stat st;
        if (stat(target, &st) == 0) list_add(&out, textf("skipped, already exists: %s", target));
        else if (apply && rename(path, target) != 0) list_add(&out, textf("failed: %s", path));
        else { list_add(&out, textf("%s -> %s", path, new_name)); count++; }
        free(new_name);
        free(target);
    }
    list_add(&out, textf("%d files %s", count, apply ? "renamed" : "would be renamed. Turn on 'Apply changes' to do it."));
    list_free(&files);
    return list_join(&out, "\n");
}
@@end
@@if use.replace_in_files

static char *replace_in_files(const Args *a, char **error) {
    const char *find = arg(a, "find");
    bool apply = !strcmp(arg(a, "apply"), "yes");
    List files = {0}, out = {0};
    size_t total = 0;
    if (!*find) return fail(error, "Enter the text to find.");
    if (!files_in(arg(a, "dir"), &files, error)) return NULL;
    for (size_t i = 0; i < files.n; i++) {
        char *text = read_text(files.v[i]);
        if (!text || !strstr(text, find)) { free(text); continue; }
        size_t count;
        char *changed = replace_all(text, find, arg(a, "replace"), &count);
        bool ok = !apply || write_file(files.v[i], changed, strlen(changed));
        list_add(&out, textf(ok ? "%s: %zu" : "%s: could not be written", files.v[i], count));
        total += ok ? count : 0;
        free(text);
        free(changed);
    }
    list_add(&out, textf("%zu matches %s", total, apply ? "replaced" : "would be replaced. Turn on 'Apply changes' to do it."));
    list_free(&files);
    return list_join(&out, "\n");
}
@@end
@@if use.hash_file

static char *hash_file(const Args *a, char **error) {
    char *path = home_path(arg(a, "path")), part[65536], hex[65];
    FILE *f = fopen(path, "rb");
    free(path);
    if (!f) return fail(error, "This file cannot be opened: %s", arg(a, "path"));
    Sha256 s;
    uint8_t digest[32];
    sha256_init(&s);
    for (size_t n; (n = fread(part, 1, sizeof part, f)) > 0;) sha256_add(&s, part, n);
    fclose(f);
    sha256_end(&s, digest);
    to_hex(digest, 32, hex);
    return textf("%s  %s", hex, arg(a, "path"));
}
@@end
@@if use.disk_usage

typedef struct { char *name; long long size; } Entry;
static int by_size(const void *a, const void *b) {
    long long x = ((const Entry *)a)->size, y = ((const Entry *)b)->size;
    return (y > x) - (y < x);
}
static char *disk_usage(const Args *a, char **error) {
    List files = {0};
    if (!files_in(arg(a, "dir"), &files, error)) return NULL;
    char *root = home_path(arg(a, "dir"));
    size_t skip = strlen(root), n = 0;
    if (skip && root[skip - 1] != '/') skip++;
    free(root);
    Entry *e = NULL;
    long long total = 0;
    for (size_t i = 0; i < files.n; i++) {
        const char *rel = files.v[i] + skip, *slash = strchr(rel, '/');
        char *name = dup_part(rel, slash ? (size_t)(slash - rel) + 1 : strlen(rel));
        size_t k = 0;
        while (k < n && strcmp(e[k].name, name)) k++;
        if (k == n) { e = mem(e, ++n * sizeof *e); e[k] = (Entry){name, 0}; } else free(name);
        long long size = size_of(files.v[i]);
        e[k].size += size;
        total += size;
    }
    if (n) qsort(e, n, sizeof *e, by_size);
    Buf b = {0};
    for (size_t k = 0; k < n; k++) { buf_printf(&b, "%10s  %s\n", size_text(e[k].size), e[k].name); free(e[k].name); }
    buf_printf(&b, "%10s  total", size_text(total));
    free(e);
    list_free(&files);
    return buf_take(&b);
}
@@end
@@if use.json_format

/* ---- documents ---------------------------------------------------------------------------------------- */
static char *json_format(const Args *a, char **error) {
    Json *j = json_parse(arg(a, "text"), error);
    if (!j) return NULL;
    Buf b = {0};
    json_write(&b, j, 2, 0);
    json_free(j);
    return buf_take(&b);
}
@@end
@@if use.markdown_to_html

static void escape(Buf *b, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) switch (s[i]) {
        case '&': buf_puts(b, "&amp;"); break;
        case '<': buf_puts(b, "&lt;"); break;
        case '>': buf_puts(b, "&gt;"); break;
        case '"': buf_puts(b, "&quot;"); break;
        case '\'': buf_puts(b, "&#x27;"); break;
        default: buf_putc(b, s[i]);
    }
}
/* `code`, **bold**, *italic* and [links](https://...) inside one line. */
static void inline_text(Buf *b, const char *s, size_t n) {
    static const struct { const char *mark, *tag; } styles[] = {{"`", "code"}, {"**", "strong"}, {"*", "em"}};
    for (size_t i = 0; i < n;) {
        bool done = false;
        for (int k = 0; k < 3 && !done; k++) {
            size_t m = strlen(styles[k].mark), e = i + m;
            if (strncmp(s + i, styles[k].mark, m)) continue;
            while (e + m <= n && strncmp(s + e, styles[k].mark, m)) e++;
            if (e + m > n || e == i + m) continue;
            buf_printf(b, "<%s>", styles[k].tag);
            if (k) inline_text(b, s + i + m, e - i - m); else escape(b, s + i + m, e - i - m);
            buf_printf(b, "</%s>", styles[k].tag);
            i = e + m;
            done = true;
        }
        if (!done && s[i] == '[') {
            size_t e = i;
            while (e < n && s[e] != ']') e++;
            size_t u = e + 2, z = u;
            while (z < n && s[z] != ')' && s[z] != ' ') z++;
            const char *url = s + u;
            if (e + 1 < n && s[e + 1] == '(' && z < n && s[z] == ')' && (starts_with(url, "http://") || starts_with(url, "https://") || *url == '/' || *url == '#' || starts_with(url, "mailto:"))) {
                buf_puts(b, "<a href=\"");
                escape(b, url, z - u);
                buf_puts(b, "\">");
                inline_text(b, s + i + 1, e - i - 1);
                buf_puts(b, "</a>");
                i = z + 1;
                done = true;
            }
        }
        if (!done) escape(b, s + i++, 1);
    }
}
static char *markdown_to_html(const Args *a, char **error) {
    (void)error;
    Buf b = {0}, para = {0};
    bool in_list = false, in_code = false;
    for (const char *p = arg(a, "text"), *end = p + strlen(p); p <= end;) {
        size_t n = strcspn(p, "\n");
        char *line = dup_part(p, n), *t = trimmed(line);
        size_t level = strspn(line, "#");
        bool last = p + n >= end, fence = starts_with(line, "```"), item = !in_code && (starts_with(t, "- ") || starts_with(t, "* ")), heading = level >= 1 && level <= 6 && line[level] == ' ';
        if (in_code && !fence) { if (!last || n) { escape(&b, line, n); buf_putc(&b, '\n'); } }
        else if (!fence && !item && !heading && *t) { if (para.n) buf_putc(&para, ' '); buf_puts(&para, t); }
        else {
            if (para.n) { buf_puts(&b, "<p>"); inline_text(&b, para.p, para.n); buf_puts(&b, "</p>\n"); para.n = 0; }
            if (in_list && !item) { buf_puts(&b, "</ul>\n"); in_list = false; }
            if (fence) { buf_puts(&b, in_code ? "</code></pre>\n" : "<pre><code>\n"); in_code = !in_code; }
            else if (item) { if (!in_list) buf_puts(&b, "<ul>\n"); in_list = true; buf_puts(&b, "<li>"); inline_text(&b, t + 2, strlen(t + 2)); buf_puts(&b, "</li>\n"); }
            else if (heading) { char *h = trimmed(line + level); buf_printf(&b, "<h%zu>", level); inline_text(&b, h, strlen(h)); buf_printf(&b, "</h%zu>\n", level); free(h); }
        }
        free(line);
        free(t);
        p += n + 1;
    }
    if (para.n) { buf_puts(&b, "<p>"); inline_text(&b, para.p, para.n); buf_puts(&b, "</p>\n"); }
    if (in_list) buf_puts(&b, "</ul>\n");
    free(para.p);
    if (b.n) b.p[--b.n] = 0;
    return buf_take(&b);
}
@@end
@@if use.text_stats

static char *text_stats(const Args *a, char **error) {
    (void)error;
    const char *t = arg(a, "text");
    size_t lines = 0, words = 0, n = strlen(t);
    for (size_t i = 0; i < n; i++) {
        lines += t[i] == '\n';
        words += !isspace((unsigned char)t[i]) && (!i || isspace((unsigned char)t[i - 1]));
    }
    lines += n && t[n - 1] != '\n';
    size_t minutes = (words + 110) / 220;
    return textf("Lines\t%zu\nWords\t%zu\nCharacters\t%zu\nBytes\t%zu\nReading time\t%zu min", lines, words, utf8_length(t), n, minutes ? minutes : 1);
}
@@end
@@if use.sort_lines

static int by_line(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static char *sort_lines(const Args *a, char **error) {
    (void)error;
    List lines = {0}, out = {0};
    for (const char *p = arg(a, "text"); *p;) { size_t n = strcspn(p, "\n"); list_add(&lines, dup_part(p, n)); p += n + (p[n] == '\n'); }
    if (lines.n) qsort(lines.v, lines.n, sizeof *lines.v, by_line);
    for (size_t i = 0; i < lines.n; i++) if (strcmp(arg(a, "unique"), "yes") || !i || strcmp(lines.v[i], lines.v[i - 1])) list_add(&out, dup_text(lines.v[i]));
    list_free(&lines);
    return list_join(&out, "\n");
}
@@end
@@if use.json_to_yaml

/* ---- converters ----------------------------------------------------------------------------------------- */
static void yaml_text(Buf *b, const char *s) {
    static const char *const words[] = {"true", "false", "null", "yes", "no", "on", "off"};
    bool plain = isalpha((unsigned char)*s) || *s == '_';
    for (const char *c = s; *c && plain; c++) plain = (*c > 0 && isalnum((unsigned char)*c)) || strchr("_ ./@-", *c);
    size_t n = strlen(s);
    plain = plain && s[n - 1] != ' ';
    for (int i = 0; i < 7; i++) plain = plain && compare_nocase(s, words[i]);
    if (plain) buf_puts(b, s); else json_quote(b, s);
}
/* first: the opening line continues after "- ", so its indentation is left out. */
static void yaml_node(Buf *b, const Json *j, int pad, bool first) {
    for (const Json *c = j->child; c; c = c->next) {
        for (int i = 0; i < pad && !first; i++) buf_putc(b, ' ');
        first = false;
        if (j->type == JSON_OBJECT) { yaml_text(b, c->key); buf_putc(b, ':'); } else buf_putc(b, '-');
        if (c->child) {
            buf_putc(b, j->type == JSON_OBJECT ? '\n' : ' ');
            yaml_node(b, c, pad + 2, j->type == JSON_ARRAY);
            continue;
        }
        buf_putc(b, ' ');
        if (c->type == JSON_STRING) yaml_text(b, c->text); else json_write(b, c, 0, 0);
        buf_putc(b, '\n');
    }
}
static char *json_to_yaml(const Args *a, char **error) {
    Json *j = json_parse(arg(a, "text"), error);
    if (!j) return NULL;
    Buf b = {0};
    if (j->child) { yaml_node(&b, j, 0, false); b.p[--b.n] = 0; }
    else if (j->type == JSON_STRING) yaml_text(&b, j->text);
    else json_write(&b, j, 0, 0);
    json_free(j);
    return buf_take(&b);
}
@@end
@@if use.csv_to_json

static char *csv_to_json(const Args *a, char **error) {
    Table t;
    if (!table_read(arg(a, "text"), &t, error)) return NULL;
    Json *list = json_new(JSON_ARRAY, NULL);
    for (size_t r = 1; r < t.n; r++) {
        Json *o = json_put(list, NULL, json_new(JSON_OBJECT, NULL));
        for (size_t c = 0; c < t.rows[0].n; c++) json_put(o, t.rows[0].v[c], json_new(json_is_number(t.rows[r].v[c]) ? JSON_NUMBER : JSON_STRING, t.rows[r].v[c]));
    }
    Buf b = {0};
    json_write(&b, list, 2, 0);
    json_free(list);
    table_free(&t);
    return buf_take(&b);
}
@@end
@@if use.json_to_csv

static char *json_to_csv(const Args *a, char **error) {
    Json *j = json_parse(arg(a, "text"), error);
    if (!j) return NULL;
    bool ok = j->type == JSON_ARRAY;
    for (Json *o = j->child; o; o = o->next) ok = ok && o->type == JSON_OBJECT;
    if (!ok) { json_free(j); return fail(error, "Expected an array of objects, like [{\"name\": \"Ada\"}]."); }
    List head = {0};
    for (Json *o = j->child; o; o = o->next) for (Json *c = o->child; c; c = c->next) {
        bool seen = false;
        for (size_t i = 0; i < head.n; i++) seen |= !strcmp(head.v[i], c->key);
        if (!seen) list_add(&head, dup_text(c->key));
    }
    Buf b = {0};
    write_row(&b, &head);
    for (Json *o = j->child; o; o = o->next) {
        List row = {0};
        for (size_t i = 0; i < head.n; i++) {
            Json *v = json_get(o, head.v[i]);
            Buf cell = {0};
            if (v && v->type == JSON_STRING) buf_puts(&cell, v->text); else if (v && v->type != JSON_NULL) json_write(&cell, v, 0, 0);
            list_add(&row, buf_take(&cell));
        }
        write_row(&b, &row);
        list_free(&row);
    }
    list_free(&head);
    json_free(j);
    return buf_take(&b);
}
@@end
@@if need.b64

static const char BASE64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
@@end
@@if use.base64_encode
static char *base64_encode(const Args *a, char **error) {
    (void)error;
    const unsigned char *s = (const unsigned char *)arg(a, "text");
    Buf b = {0};
    for (size_t n = strlen((const char *)s), i = 0; i < n; i += 3) {
        unsigned v = (unsigned)s[i] << 16 | (i + 1 < n ? s[i + 1] : 0u) << 8 | (i + 2 < n ? s[i + 2] : 0u);
        char four[4] = {BASE64[v >> 18], BASE64[v >> 12 & 63], i + 1 < n ? BASE64[v >> 6 & 63] : '=', i + 2 < n ? BASE64[v & 63] : '='};
        buf_add(&b, four, 4);
    }
    return buf_take(&b);
}
@@end
@@if use.base64_decode
static char *base64_decode(const Args *a, char **error) {
    Buf b = {0};
    unsigned v = 0, n = 0, pads = 0;
    bool bad = false;
    for (const char *s = arg(a, "text"); *s; s++) {
        const char *hit = strchr(BASE64, *s);
        if (isspace((unsigned char)*s)) continue;
        if (*s == '=') pads++; else if (!hit || pads) bad = true;
        v = v << 6 | (hit && *s != '=' ? (unsigned)(hit - BASE64) : 0);
        if (++n % 4 == 0) { char three[3] = {(char)(v >> 16), (char)(v >> 8), (char)v}; buf_add(&b, three, 3 - (pads > 2 ? 2 : pads)); }
    }
    char *out = buf_take(&b);
    if (bad || n % 4 || pads > 2) { free(out); return fail(error, "This is not valid Base64."); }
    return out;
}
@@end
@@if use.url_encode

static char *url_encode(const Args *a, char **error) {
    (void)error;
    Buf b = {0};
    for (const unsigned char *s = (const unsigned char *)arg(a, "text"); *s; s++) if ((*s < 128 && isalnum(*s)) || strchr("-_.~", *s)) buf_putc(&b, (char)*s); else buf_printf(&b, "%%%02X", *s);
    return buf_take(&b);
}
@@end
@@if use.hash_text

static char *hash_text(const Args *a, char **error) {
    (void)error;
    Sha256 s;
    uint8_t digest[32];
    char hex[65];
    sha256_init(&s);
    sha256_add(&s, arg(a, "text"), strlen(arg(a, "text")));
    sha256_end(&s, digest);
    to_hex(digest, 32, hex);
    return dup_text(hex);
}
@@end
@@if use.timestamp

static char *timestamp(const Args *a, char **error) {
    char *v = trimmed(arg(a, "value")), *end, out[64] = "";
    long long t = strtoll(v, &end, 10);
    int y, m, d, h = 0, mi = 0, s = 0;
    if (*v && !*end) {
        time_t when = (time_t)t;
        struct tm *g = gmtime(&when);
        if (g) strftime(out, sizeof out, "%Y-%m-%d %H:%M:%S UTC", g);
    } else if (sscanf(v, "%4d-%2d-%2d%*1[ T]%2d:%2d:%2d", &y, &m, &d, &h, &mi, &s) >= 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
        /* Days since 1970, see howardhinnant.github.io/date_algorithms.html */
        long long yy = y - (m <= 2), era = (yy >= 0 ? yy : yy - 399) / 400, yoe = yy - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
        snprintf(out, sizeof out, "%lld", (era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468) * 86400 + h * 3600 + mi * 60 + s);
    }
    free(v);
    return *out ? dup_text(out) : fail(error, "Use Unix seconds or YYYY-MM-DD HH:MM:SS.");
}
@@end
@@if use.csv_stats

/* ---- data ------------------------------------------------------------------------------------------------- */
static char *csv_stats(const Args *a, char **error) {
    Table t;
    if (!table_read(arg(a, "text"), &t, error)) return NULL;
    Buf b = {0};
    buf_puts(&b, "column\tfilled\tempty\tmin\tmax\tmean\n");
    for (size_t c = 0; c < t.rows[0].n; c++) {
        size_t filled = 0, numbers = 0;
        double low = INFINITY, high = -INFINITY, sum = 0, x;
        const char *first = "", *last = "";
        for (size_t r = 1; r < t.n; r++) {
            const char *s = t.rows[r].v[c];
            if (!*s) continue;
            if (!filled || strcmp(s, first) < 0) first = s;
            if (!filled || strcmp(s, last) > 0) last = s;
            filled++;
            if (number(s, &x)) { numbers++; sum += x; low = fmin(low, x); high = fmax(high, x); }
        }
        buf_printf(&b, "%s\t%zu\t%zu\t", t.rows[0].v[c], filled, t.n - 1 - filled);
        if (filled && numbers == filled) buf_printf(&b, "%.15g\t%.15g\t%.4g\n", low, high, sum / (double)numbers); else buf_printf(&b, "%s\t%s\t-\n", first, last);
    }
    buf_printf(&b, "%zu rows", t.n - 1);
    table_free(&t);
    return buf_take(&b);
}
@@end
@@if use.csv_filter

static char *csv_filter(const Args *a, char **error) {
    Table t;
    if (!table_read(arg(a, "text"), &t, error)) return NULL;
    int c = column(&t.rows[0], arg(a, "column"), error);
    Buf b = {0};
    for (size_t r = 0; r < t.n && c >= 0; r++) if (!r || find_nocase(t.rows[r].v[c], arg(a, "contains"))) write_row(&b, &t.rows[r]);
    table_free(&t);
    return c >= 0 ? buf_take(&b) : NULL;
}
@@end
@@if use.csv_sort

/* Numbers first, in numeric order, then text. */
static int compare_cells(const char *a, const char *b) {
    double x, y;
    bool m = number(a, &x), n = number(b, &y);
    return m && n ? (x > y) - (x < y) : m ? -1 : n ? 1 : compare_nocase(a, b);
}
static char *csv_sort(const Args *a, char **error) {
    Table t;
    if (!table_read(arg(a, "text"), &t, error)) return NULL;
    int c = column(&t.rows[0], arg(a, "column"), error), sign = strcmp(arg(a, "order"), "desc") ? 1 : -1;
    Buf b = {0};
    if (c >= 0) {
        /* Merge sort, bottom up: stable, so equal rows keep their order. */
        List *from = t.rows + 1, *to = mem(NULL, t.n * sizeof *to), *own = to;
        size_t n = t.n - 1;
        for (size_t width = 1; width < n; width *= 2) {
            for (size_t lo = 0; lo < n; lo += 2 * width) {
                size_t mid = lo + width < n ? lo + width : n, hi = lo + 2 * width < n ? lo + 2 * width : n, i = lo, j = mid;
                for (size_t k = lo; k < hi; k++) to[k] = i < mid && (j >= hi || sign * compare_cells(from[i].v[c], from[j].v[c]) <= 0) ? from[i++] : from[j++];
            }
            List *swap = from; from = to; to = swap;
        }
        write_row(&b, &t.rows[0]);
        for (size_t r = 0; r < n; r++) write_row(&b, &from[r]);
        if (from != t.rows + 1) memcpy(t.rows + 1, from, n * sizeof *from);
        free(own);
    }
    table_free(&t);
    return c >= 0 ? buf_take(&b) : NULL;
}
@@end
@@if use.system_info

/* ---- system ------------------------------------------------------------------------------------------------- */
static char *system_info(const Args *a, char **error) {
    (void)a; (void)error;
    char folder[2048] = "";
#ifdef _WIN32
    SYSTEM_INFO info;
    char host[256] = "";
    DWORD size = sizeof host;
    GetNativeSystemInfo(&info);
    GetComputerNameA(host, &size);
    GetCurrentDirectoryA(sizeof folder, folder);
    return textf("System\tWindows\nMachine\t%s\nProcessors\t%lu\nHost\t%s\nRuntime\tnative, built with C\nFolder\t%s", info.wProcessorArchitecture == 12 ? "arm64" : "x86_64", info.dwNumberOfProcessors, host, folder);
#else
    struct utsname u;
    if (uname(&u) != 0) memset(&u, 0, sizeof u);
    return textf("System\t%s %s\nMachine\t%s\nProcessors\t%ld\nHost\t%s\nRuntime\tnative, built with C\nFolder\t%s", u.sysname, u.release, u.machine, sysconf(_SC_NPROCESSORS_ONLN), u.nodename, getcwd(folder, sizeof folder) ? folder : "?");
#endif
}
@@end
@@if need.notes

/* ---- notes: one line per note in a file in the home folder ------------------------------------------------------ */
static List read_notes(void) {
    char *path = home_path("~/.@@{app.slug}-notes.txt"), *text = read_file(path, NULL);
    List notes = {0};
    for (char *p = text; p && *p;) { size_t n = strcspn(p, "\n"); if (n) list_add(&notes, dup_part(p, n)); p += n + (p[n] == '\n'); }
    free(path);
    free(text);
    return notes;
}
@@end
@@if use.note_add || use.note_remove
static bool save_notes(const List *notes, char **error) {
    char *path = home_path("~/.@@{app.slug}-notes.txt");
    Buf b = {0};
    for (size_t i = 0; i < notes->n; i++) buf_printf(&b, "%s\n", notes->v[i]);
    bool ok = write_file(path, b.p ? b.p : "", b.n);
    if (!ok) fail(error, "Cannot write %s", path);
    free(path);
    free(b.p);
    return ok;
}
@@end
@@if use.note_add
static char *note_add(const Args *a, char **error) {
    char *text = trimmed(arg(a, "text"));
    for (char *c = text; *c; c++) if (*c == '\n' || *c == '\r' || *c == '\t') *c = ' ';
    if (!*text) { free(text); return fail(error, "The note is empty."); }
    List notes = read_notes();
    list_add(&notes, text);
    char *out = save_notes(&notes, error) ? textf("Saved as note %zu.", notes.n) : NULL;
    list_free(&notes);
    return out;
}
@@end
@@if use.note_list
static char *note_list(const Args *a, char **error) {
    (void)a; (void)error;
    List notes = read_notes();
    if (!notes.n) return dup_text("No notes yet.");
    Buf b = {0};
    for (size_t i = 0; i < notes.n; i++) buf_printf(&b, "%s%zu\t%s", i ? "\n" : "", i + 1, notes.v[i]);
    list_free(&notes);
    return buf_take(&b);
}
@@end
@@if use.note_remove
static char *note_remove(const Args *a, char **error) {
    List notes = read_notes();
    long i = strtol(arg(a, "number"), NULL, 10);
    if (i < 1 || (size_t)i > notes.n) { list_free(&notes); return fail(error, "There is no note %s.", arg(a, "number")); }
    char *out = textf("Removed: %s", notes.v[i - 1]);
    free(notes.v[i - 1]);
    memmove(notes.v + i - 1, notes.v + i, (notes.n - (size_t)i) * sizeof *notes.v);
    notes.n--;
    if (!save_notes(&notes, error)) { free(out); out = NULL; }
    list_free(&notes);
    return out;
}
@@end
@@for c in cmds
@@if c.custom

/* @@{c.help|comment} */
static char *@@{c.id}(const Args *a, char **error) {
    /* Your code goes here. As a start it fills the text below with the values entered. */
    (void)a; (void)error;
    char *out = dup_text("@@{c.template|json}");
@@if c.params
    char *next;
@@end
@@for p in c.params
    next = replace_all(out, "{@@{p.name}}", arg(a, "@@{p.name}"), NULL);
    free(out);
    out = next;
@@end
    return out;
}
@@end
@@end

const Command commands[] = {
@@for c in cmds
    {"@@{c.id}", "@@{c.name}", "@@{c.title|json}", "@@{c.help|json}", @@{c.id}, {
@@for p in c.params
        {"@@{p.name}", "@@{p.label|json}", "@@{p.type}", "@@{p.default|json}", "@@{p.choice_list|json}"},
@@end
        {0}}},
@@end
};
const int command_count = sizeof commands / sizeof *commands;

const Command *find_command(const char *id) {
    for (int i = 0; i < command_count; i++) if (!strcmp(commands[i].id, id) || !strcmp(commands[i].name, id)) return &commands[i];
    return NULL;
}
char *run(const char *id, const Args *args, char **error) {
    const Command *c = find_command(id);
    if (!c) return fail(error, "Unknown command: %s", id);
    (void)textf;
    Args values = {0};
    for (const Param *p = c->params; p->name; p++) args_set(&values, p->name, args_has(args, p->name) ? arg(args, p->name) : p->fallback);
    char *out = c->run(&values, error);
    args_free(&values);
    return out;
}
