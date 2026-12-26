/* check.c - built-in checks per language and the bridge to installed compilers. */
#define _GNU_SOURCE
#include "check.h"
#include "json.h"
#include <ctype.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static Problem *add(Problems *o, int line, int col, int len, bool error, const char *fmt, ...) PRINTF_LIKE(6, 7);
static Problem *add(Problems *o, int line, int col, int len, bool error, const char *fmt, ...) {
    static Problem spill;
    Problem *p = o->n < COUNT(o->v) ? &o->v[o->n++] : &spill;
    *p = (Problem){.line = line, .col = MAX(col, 0), .len = MAX(len, 1), .error = error};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->msg, sizeof p->msg, fmt, ap);
    va_end(ap);
    return p;
}
static void set_fix(Problem *p, int line, int col, const char *text, const char *label) { p->fix_line = line; p->fix_col = col; STR_SET(p->fix, text); STR_SET(p->fix_label, label); }

typedef struct { const char *s; int n; u8 *k; int st; } Ln;              /* one line with its colouring */

static int last_code(const Ln *l) { int i = l->n; while (i > 0 && (l->k[i - 1] == SY_COMMENT || isspace((u8)l->s[i - 1]))) i--; return i; }
static int first_code(const Ln *l) { int i = 0; while (i < l->n && (l->k[i] == SY_COMMENT || isspace((u8)l->s[i]))) i++; return i; }
static bool begins(const Ln *l, int i, const char *w) { int n = (int)strlen(w); return i + n <= l->n && !memcmp(l->s + i, w, (size_t)n) && (i + n == l->n || !syn_is_word(l->s[i + n])); }

/* ---- brackets and strings, for every language that has them ------------------------------------ */
static void check_brackets(SynLang lang, const Ln *l, int nl, Problems *o) {
    struct { char c; int line, col; } st[512]; int sp = 0;
    for (int i = 0; i < nl; i++) {
        for (int j = 0; j < l[i].n; j++) {
            char c = l[i].s[j];
            if (l[i].k[j] == SY_STRING || l[i].k[j] == SY_COMMENT) continue;
            if (c == '(' || c == '[' || c == '{') { if (sp < COUNT(st)) { st[sp].c = c; st[sp].line = i; st[sp++].col = j; } continue; }
            if (c != ')' && c != ']' && c != '}') continue;
            if (lang == L_SHELL && c == ')') { if (sp && st[sp - 1].c == '(') sp--; continue; }        /* case patterns */
            char open = c == ')' ? '(' : c == ']' ? '[' : '{';
            if (sp && st[sp - 1].c == open) { sp--; continue; }
            if (!sp) { add(o, i, j, 1, true, "This %c has no matching %c.", c, open); return; }
            char want = st[sp - 1].c == '(' ? ')' : st[sp - 1].c == '[' ? ']' : '}';
            Problem *p = add(o, i, j, 1, true, "Expected %c here: the %c on line %d is still open.", want, st[sp - 1].c, st[sp - 1].line + 1);
            set_fix(p, i, j, (char[]){want, 0}, want == ')' ? "Insert )" : want == ']' ? "Insert ]" : "Insert }");
            return;                                                   /* everything after a mismatch would be noise */
        }
    }
    if (sp) {
        char c = st[sp - 1].c, want = c == '(' ? ')' : c == '[' ? ']' : '}';
        Problem *p = add(o, st[sp - 1].line, st[sp - 1].col, 1, true, "This %c is never closed.", c);
        int at = c == '{' ? nl - 1 : st[sp - 1].line;
        if (c == '{') { while (at > 0 && !l[at].n) at--; set_fix(p, at, l[at].n, "\n}", "Add } at the end"); }
        else set_fix(p, at, last_code(&l[at]) - (last_code(&l[at]) > 0 && l[at].s[last_code(&l[at]) - 1] == ';'), (char[]){want, 0}, "Close it on this line");
    }
}
static void check_strings(SynLang lang, const Ln *l, int nl, Problems *o) {
    if (lang == L_SHELL || lang == L_SQL || lang == L_YAML || lang == L_PHP || lang == L_DOCKER || lang == L_BATCH || lang == L_INI) return;     /* strings may span lines or stand alone */
    for (int i = 0; i < nl; i++) {
        if (l[i].st) continue;                                        /* the line starts inside a longer string */
        for (int j = 0; j < l[i].n;) {
            char q = l[i].s[j];
            if (l[i].k[j] != SY_STRING && !(lang == L_JSON && l[i].k[j] == SY_FUNC)) { j++; continue; }
            if (q == '`' || (q != '"' && q != '\'') || !strncmp(l[i].s + j, "\"\"\"", 3) || !strncmp(l[i].s + j, "'''", 3)) break;
            int e = j + 1;
            while (e < l[i].n && l[i].s[e] != q) e += l[i].s[e] == '\\' ? 2 : 1;
            if (e >= l[i].n && !(l[i].n && l[i].s[l[i].n - 1] == '\\')) { Problem *p = add(o, i, j, l[i].n - j, true, "This text is never closed. Add a %c.", q); set_fix(p, i, last_code(&l[i]), (char[]){q, 0}, "Add the closing quote"); return; }
            j = e + 1;
        }
    }
}
/* ---- missing semicolons: only for statements that cannot continue on the next line --------------- */
static void check_semicolons(SynLang lang, const Ln *l, int nl, Problems *o) {
    static const char *const starts[] = {"return", "break", "continue", "throw", "echo", "goto", "import", "package", "using"};
    int depth = 0;
    for (int i = 0; i < nl; i++) {
        int a = first_code(&l[i]), e = last_code(&l[i]), before = depth;
        for (int j = 0; j < l[i].n; j++) if (l[i].k[j] == SY_PUNCT) depth += (l[i].s[j] == '(' || l[i].s[j] == '[') - (l[i].s[j] == ')' || l[i].s[j] == ']');
        if (a >= e || before || depth || l[i].st) continue;
        char z = l[i].s[e - 1];
        if (l[i].s[a] == '#' || l[i].s[a] == '@' || (!syn_is_word(z) && z != ')' && z != ']' && z != '"' && z != '\'')) continue;
        static const char *const blocks[] = {"for", "while", "if", "else", "switch", "do", "try", "catch"};
        bool stmt = false, block = false;
        for (int k = 0; k < COUNT(blocks); k++) block |= begins(&l[i], a, blocks[k]);
        if (block && z == ')') continue;                               /* the body follows on the next line */
        for (int k = 0; k < COUNT(starts); k++) stmt |= begins(&l[i], a, starts[k]);
        for (int j = a; j < e && !stmt; j++)                           /* a plain assignment */
            stmt = l[i].k[j] == SY_PUNCT && l[i].s[j] == '=' && j > 0 && !strchr("=<>!+-*/|&^%", l[i].s[j - 1]) && j + 1 < e && l[i].s[j + 1] != '=' && l[i].s[j + 1] != '>';
        if (lang == L_JAVA && begins(&l[i], a, "return") && e - a > 6 && strstr(l[i].s + a, "switch")) stmt = false;
        if (!stmt) continue;
        int nx = i + 1;
        while (nx < nl && first_code(&l[nx]) >= last_code(&l[nx])) nx++;
        if (nx == nl) continue;
        char f = l[nx].s[first_code(&l[nx])];
        if (!syn_is_word(f) && f != '}' && f != '$' && f != '#' && f != '*') continue;      /* an operator, a brace or a string continues the statement */
        if (f == '#' && lang != L_PHP) continue;
        Problem *p = add(o, i, e - 1, 1, true, "A semicolon seems to be missing here.");
        set_fix(p, i, e, ";", "Insert ;");
    }
}
static void check_python(const Ln *l, int nl, Problems *o) {
    static const char *const heads[] = {"if", "elif", "else", "for", "while", "def", "class", "try", "except", "finally", "with", "match", "case", "async def", "async for", "async with"};
    int depth = 0, prev_indent = 0; bool prev_opens = false;
    for (int i = 0; i < nl; i++) {
        int a = first_code(&l[i]), e = last_code(&l[i]), start_depth = depth;
        for (int j = 0; j < l[i].n; j++) if (l[i].k[j] == SY_PUNCT) depth += (strchr("([{", l[i].s[j]) != NULL) - (strchr(")]}", l[i].s[j]) != NULL);
        if (a >= e || l[i].st || start_depth) { if (start_depth && !depth && e > 0) prev_opens = l[i].s[e - 1] == ':'; continue; }
        int ind = 0; bool tab = false, space = false;
        for (int j = 0; j < a; j++) { tab |= l[i].s[j] == '\t'; space |= l[i].s[j] == ' '; ind += l[i].s[j] == '\t' ? 8 : 1; }
        if (tab && space) add(o, i, 0, a, true, "This line mixes tabs and spaces. Use spaces only.");
        else if (ind > prev_indent && !prev_opens && i) add(o, i, 0, MAX(a, 1), true, "Unexpected indentation: the line above does not open a block.");
        else if (ind <= prev_indent && prev_opens) add(o, i, 0, MAX(a, 1), true, "This line should be indented: the line above opens a block.");
        bool head = false;
        for (int k = 0; k < COUNT(heads); k++) if (begins(&l[i], a, heads[k])) head = (k < 11 || k > 12) || strchr(l[i].s + a, ':') == NULL ? k != 11 && k != 12 : false;
        bool colon = false;
        for (int j = a, d = 0; j < e; j++) if (l[i].k[j] == SY_PUNCT) { d += (strchr("([{", l[i].s[j]) != NULL) - (strchr(")]}", l[i].s[j]) != NULL); colon |= l[i].s[j] == ':' && d == 0; }
        if (head && !colon && !depth && l[i].s[e - 1] != '\\') { Problem *p = add(o, i, e - 1, 1, true, "This line needs a colon at the end."); set_fix(p, i, e, ":", "Insert :"); }
        prev_indent = ind; prev_opens = !depth && l[i].s[e - 1] == ':';
        if (l[i].s[e - 1] == '\\') { while (i + 1 < nl && last_code(&l[i]) && l[i].s[last_code(&l[i]) - 1] == '\\') i++; int q = last_code(&l[i]); prev_opens = q > 0 && l[i].s[q - 1] == ':'; }
    }
}
static void check_html(const Ln *l, int nl, Problems *o) {
    static const char *const empty = " area base br col embed hr img input link meta source track wbr !doctype path circle rect line ";
    struct { char name[24]; int line, col; } st[256]; int sp = 0;
    for (int i = 0; i < nl; i++) for (int j = 0; j < l[i].n; j++) {
        if (l[i].s[j] != '<' || l[i].k[j] != SY_TAG) continue;
        bool close = j + 1 < l[i].n && l[i].s[j + 1] == '/';
        int a = j + 1 + close, e = a;
        while (e < l[i].n && (syn_is_word(l[i].s[e]) || l[i].s[e] == '-' || l[i].s[e] == '!')) e++;
        if (e == a) continue;
        char nm[24]; snprintf(nm, sizeof nm, "%.*s", MIN(e - a, 23), l[i].s + a);
        for (char *q = nm; *q; q++) *q = (char)tolower((u8)*q);
        if (strstr(empty, tf(" %s ", nm))) {
            if (str_eq(nm, "img") && !strstr(tf("%.*s", l[i].n - j, l[i].s + j), "alt=")) add(o, i, j, e - j, false, "Add alt=\"...\" so screen readers can describe this picture.");
            continue;
        }
        if (!close) {
            int q = e; while (q < l[i].n && !(l[i].s[q] == '>' && l[i].k[q] == SY_TAG)) q++;
            if (q < l[i].n && l[i].s[q - 1] == '/') continue;
            if (sp < COUNT(st)) { STR_SET(st[sp].name, nm); st[sp].line = i; st[sp++].col = j; }
        } else if (sp && str_eq(st[sp - 1].name, nm)) sp--;
        else {
            int up = sp - 1; while (up >= 0 && !str_eq(st[up].name, nm)) up--;
            if (up < 0) add(o, i, j, e - j, true, "</%s> closes a tag that was never opened.", nm);
            else { Problem *p = add(o, i, j, e - j, true, "Close <%s> from line %d first.", st[sp - 1].name, st[sp - 1].line + 1); set_fix(p, i, j, tf("</%s>", st[sp - 1].name), tf("Insert </%s>", st[sp - 1].name)); }
            return;
        }
    }
    if (sp) add(o, st[sp - 1].line, st[sp - 1].col, (int)strlen(st[sp - 1].name) + 1, true, "<%s> is never closed.", st[sp - 1].name);
}
static void check_css(const Ln *l, int nl, Problems *o) {
    int depth = 0, paren = 0;
    for (int i = 0; i < nl; i++) {
        int a = first_code(&l[i]), e = last_code(&l[i]), start = depth, start_paren = paren;
        for (int j = 0; j < l[i].n; j++) if (l[i].k[j] == SY_PUNCT) { depth += (l[i].s[j] == '{') - (l[i].s[j] == '}'); paren += (l[i].s[j] == '(') - (l[i].s[j] == ')'); }
        if (a >= e || !start || depth != start || start_paren || paren || strchr("{};,", l[i].s[e - 1])) continue;
        const char *c = memchr(l[i].s + a, ':', (size_t)(e - a));
        if (!c) continue;
        int nx = i + 1; while (nx < nl && first_code(&l[nx]) >= last_code(&l[nx])) nx++;
        if (nx < nl && l[nx].s[first_code(&l[nx])] != '}' && memchr(l[nx].s, ':', (size_t)l[nx].n)) { Problem *p = add(o, i, e - 1, 1, true, "A semicolon is missing after this declaration."); set_fix(p, i, e, ";", "Insert ;"); }
    }
}
static void check_yaml(const Ln *l, int nl, Problems *o) {
    for (int i = 0; i < nl; i++) {
        int a = first_code(&l[i]), e = last_code(&l[i]);
        if (a >= e) continue;
        if (memchr(l[i].s, '\t', (size_t)a)) { add(o, i, 0, a, true, "YAML does not allow tabs for indentation. Use spaces."); continue; }
        for (int j = a; j < e; j++) {
            if (l[i].k[j] == SY_STRING || !syn_is_word(l[i].s[j])) break;
            if (j + 2 < e && l[i].s[j + 1] == ':' && l[i].s[j + 2] != ' ' && l[i].s[j + 2] != '/') { Problem *p = add(o, i, j + 1, 1, true, "Put a space after the colon."); set_fix(p, i, j + 2, " ", "Insert a space"); break; }
        }
    }
}
static void check_ini(const Ln *l, int nl, Problems *o) {
    for (int i = 0; i < nl; i++) { int a = first_code(&l[i]), e = last_code(&l[i]); if (a < e && l[i].s[a] != '[' && !memchr(l[i].s, '=', (size_t)l[i].n)) add(o, i, a, e - a, true, "Expected name = value."); }
}

void check_text(SynLang lang, const char *text, int len, Problems *o) {
    o->n = 0;
    if (lang == L_PLAIN || lang == L_MARKDOWN || len > 400000) return;
    int nl = 1, st = 0, c = 0;
    for (int i = 0; i < len; i++) nl += text[i] == '\n';
    Ln *l = xmalloc(sizeof(Ln) * (size_t)nl);
    u8 *kinds = xmalloc((size_t)len + 1);
    for (int i = 0; i <= len && c < nl; c++) {
        int e = i; while (e < len && text[e] != '\n') e++;
        l[c] = (Ln){text + i, e - i, kinds + i, st};
        st = syn_line(lang, st, text + i, e - i, kinds + i);
        i = e + 1;
    }
    nl = c;
    if (lang == L_JSON) {
        JMem *mem; JError e;
        const char *p = text; while (isspace((u8)*p)) p++;
        if (*p && !json_parse(text, (size_t)len, &mem, &e)) { int ln = 0, col = 0; for (int i = 0; i < e.pos && i < len; i++) if (text[i] == '\n') { ln++; col = 0; } else col++; add(o, ln, col, 1, true, "%s", e.msg); }
        else if (!*p) mem = NULL;
        json_free(mem);
    } else {
        check_strings(lang, l, nl, o);
        if (!o->n && lang != L_HTML && lang != L_YAML && lang != L_INI && lang != L_DOCKER && lang != L_BATCH && lang != L_SHELL) check_brackets(lang, l, nl, o);
        if (!o->n && (lang == L_C || lang == L_CPP || lang == L_JAVA || lang == L_PHP)) check_semicolons(lang, l, nl, o);
        if (lang == L_PYTHON) check_python(l, nl, o);
        if (lang == L_HTML) check_html(l, nl, o);
        if (lang == L_CSS) check_css(l, nl, o);
        if (lang == L_YAML) check_yaml(l, nl, o);
        if (lang == L_INI) check_ini(l, nl, o);
    }
    free(kinds); free(l);
}

/* ---- deep check: the project is written to a private folder and the real tool looks at it --------- */
static struct { pid_t pid; int fd; Buf out; char dir[64], file[256]; } job = {.pid = 0};
static bool on_path(const char *prog) {
    const char *path = getenv("PATH");
    for (const char *p = path ? path : ""; *p;) { size_t n = strcspn(p, ":"); if (access(tf("%.*s/%s", (int)n, p, prog), X_OK) == 0) return true; p += n + (p[n] == ':'); }
    return false;
}
static const struct { SynLang l; const char *tool, *cmd; } TOOLS[] = {      /* %s: path of the file inside the project */
    {L_PYTHON, "python3", "python3 -c 'import ast,sys; ast.parse(open(sys.argv[1]).read(), sys.argv[1])' '%s'"}, {L_JS, "node", "node --check '%s'"}, {L_PHP, "php", "php -d display_errors=1 -l '%s'"},
    {L_C, "cc", "cc -std=gnu17 -Wall -Wextra -fsyntax-only '%s'"}, {L_CPP, "c++", "c++ -std=c++20 -Wall -Wextra -fsyntax-only '%s'"}, {L_GO, "gofmt", "gofmt -e '%s' >/dev/null"}, {L_JAVA, "javac", "javac -proc:none -Xlint:all -d .out src/app/*.java"},
    {L_SHELL, "sh", "sh -n '%s'"}, {L_TS, "tsc", "tsc --noEmit --pretty false"},
};
bool deep_check_available(SynLang lang, const char **tool) {
    static signed char known[COUNT(TOOLS)];
    for (int i = 0; i < COUNT(TOOLS); i++) if (TOOLS[i].l == lang) { if (!known[i]) known[i] = on_path(TOOLS[i].tool) ? 1 : -1; *tool = TOOLS[i].tool; return known[i] > 0; }
    return false;
}
bool deep_check_start(const FileSet *files, const char *path, SynLang lang) {
    const char *cmd = NULL;
    for (int i = 0; i < COUNT(TOOLS); i++) if (TOOLS[i].l == lang) cmd = TOOLS[i].cmd;
    if (job.pid || !cmd || strchr(path, '\'')) return false;
    STR_SET(job.dir, "/tmp/ctapj-check-XXXXXX"); STR_SET(job.file, path);
    int fd[2];
    if (!mkdtemp(job.dir) || !gen_write_dir(files, job.dir) || pipe(fd) != 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        dup2(fd[1], 1); dup2(fd[1], 2); close(fd[0]);
        if (chdir(job.dir) != 0) _exit(1);
        alarm(40);
        char line[1024];
        snprintf(line, sizeof line, strstr(cmd, "%s") ? "%.*s%s%s" : "%.*s", strstr(cmd, "%s") ? (int)(strstr(cmd, "%s") - cmd) : (int)strlen(cmd), cmd, path, strstr(cmd, "%s") ? strstr(cmd, "%s") + 2 : "");
        execl("/bin/sh", "sh", "-c", line, (char *)NULL);
        _exit(127);
    }
    close(fd[1]);
    if (pid < 0) { close(fd[0]); return false; }
    fcntl(fd[0], F_SETFL, O_NONBLOCK);
    job.pid = pid; job.fd = fd[0]; job.out.n = 0;
    return true;
}
/* Understands "file:12:5: error: text", "file:12: text", 'File "x", line 12' and "on line 12". */
static void parse_output(const char *s, const char *file, Problems *o) {
    LineIter it = {s};
    int pending = -1;
    const char *base = path_base(file);
    for (const char *l; (l = next_line(&it));) {
        const char *f = strstr(l, base), *q;
        int line = 0, col = 0;
        if (f && f[strlen(base)] == ':' && sscanf(f + strlen(base), ":%d:%d", &line, &col) >= 1) {
            q = f + strlen(base) + 1; q += strspn(q, "0123456789:, "); while (*q == ' ') q++;
            if (!*q) { pending = line; continue; }
            if (strstr(q, "note:") == q) continue;
            bool warn = !strncmp(q, "warning", 7);
            if (!strncmp(q, "error: ", 7)) q += 7; else if (!strncmp(q, "warning: ", 9)) q += 9; else if (!strncmp(q, "fatal error: ", 13)) q += 13;
            add(o, MAX(line - 1, 0), MAX(col - 1, 0), 1, !warn, "%s", q);
        } else if (f && (q = strstr(l, "(")) && f[strlen(base)] == '(' && sscanf(q, "(%d,%d)", &line, &col) == 2) add(o, line - 1, col - 1, 1, true, "%s", strstr(q, "): ") ? strstr(q, "): ") + 3 : q);
        else if ((q = strstr(l, " on line ")) && sscanf(q, " on line %d", &line) == 1) { if (f) add(o, line - 1, 0, 1, true, "%.*s", (int)MIN((size_t)(strstr(l, " in ") ? strstr(l, " in ") - l : q - l), (size_t)150), l); }
        else if ((q = strstr(l, ", line ")) && f) { sscanf(q, ", line %d", &pending); }
        else if (pending > 0 && strstr(l, "Error: ")) { add(o, pending - 1, 0, 1, true, "%s", strstr(l, "Error: ") + 7); pending = -1; }
    }
}
int deep_check_poll(Problems *o) {
    if (!job.pid) return -1;
    char part[8192];
    ssize_t n;
    while ((n = read(job.fd, part, sizeof part)) > 0) if (job.out.n < 1u << 20) buf_add(&job.out, part, (size_t)n);
    int status;
    if (waitpid(job.pid, &status, WNOHANG) == 0) return 0;
    while ((n = read(job.fd, part, sizeof part)) > 0) buf_add(&job.out, part, (size_t)n);
    close(job.fd);
    job.pid = 0;
    o->n = 0;
    parse_output(job.out.p ? job.out.p : "", job.file, o);
    pid_t rm = fork();                                         /* the folder name comes from mkdtemp, never from the user */
    if (rm == 0) { execlp("rm", "rm", "-rf", "--", job.dir, (char *)NULL); _exit(1); }
    if (rm > 0) waitpid(rm, NULL, 0);
    return 1;
}
