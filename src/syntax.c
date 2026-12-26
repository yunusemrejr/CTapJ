/* syntax.c - table-driven line lexer. Fast enough to re-colour only what is on screen. */
#include "syntax.h"

#define C_KW "if else for while do switch case default break continue return goto sizeof typedef struct union enum static const extern inline volatile restrict register #include #define #ifdef #ifndef #if #elif #else #endif #pragma #undef NULL true false _Static_assert"
#define C_TY "void char short int long float double signed unsigned bool size_t ssize_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t FILE va_list"
#define JS_KW "async await break case catch class const continue debugger default delete do else export extends finally for from function get if import in instanceof let new null of return set static super switch this throw true false try typeof undefined var void while with yield"

const SynInfo SYN[L_COUNT] = {
    [L_PLAIN]  = {"Text", "", "", NULL, NULL, NULL, "", false},
    [L_C]      = {"C", C_KW, C_TY, "//", "/*", "*/", "\"'", true},
    [L_CPP]    = {"C++", C_KW " class namespace template typename public private protected virtual override final new delete this throw try catch using operator friend explicit constexpr noexcept nullptr auto decltype co_await co_return consteval concept requires", C_TY " std string string_view vector map set pair optional unique_ptr shared_ptr", "//", "/*", "*/", "\"'", true},
    [L_JAVA]   = {"Java", "abstract assert break case catch class const continue default do else enum extends final finally for goto if implements import instanceof interface native new package private protected public record return sealed static strictfp super switch synchronized this throw throws transient try var volatile while yield true false null", "boolean byte char double float int long short void String Object List Map Integer Long Double Boolean Path IOException Exception", "//", "/*", "*/", "\"'", true},
    [L_JS]     = {"JavaScript", JS_KW, "Array Object String Number Boolean Map Set Promise Error JSON Math Date RegExp Buffer URL document window console process", "//", "/*", "*/", "\"'`", true},
    [L_TS]     = {"TypeScript", JS_KW " interface type enum implements readonly declare namespace abstract as is keyof infer satisfies private protected public override", "string number boolean unknown any never object Record Partial Array Object String Number Boolean Map Set Promise Error JSON Math Date Buffer URL console process", "//", "/*", "*/", "\"'`", true},
    [L_GO]     = {"Go", "break case chan const continue default defer else fallthrough for func go goto if import interface map package range return select struct switch type var nil true false iota", "bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr any len cap append make new min max panic", "//", "/*", "*/", "\"'`", true},
    [L_RUST]   = {"Rust", "as async await break const continue crate dyn else enum extern false fn for if impl in let loop match mod move mut pub ref return self Self static struct super trait true type unsafe use where while", "bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize String Vec Option Result Box Some None Ok Err HashMap", "//", "/*", "*/", "\"", true},
    [L_PHP]    = {"PHP", "abstract and array as break case catch class clone const continue declare default do echo else elseif extends final finally fn for foreach function global if implements include instanceof interface match namespace new or print private protected public readonly require return static switch throw trait try use var while yield true false null <?php", "string int float bool mixed void self iterable object callable PDO Exception Throwable RuntimeException", "//", "/*", "*/", "\"'", true},
    [L_PYTHON] = {"Python", "and as assert async await break case class continue def del elif else except finally for from global if import in is lambda match nonlocal not or pass raise return try while with yield True False None", "int float str bool bytes list dict set tuple object type range len print open self super Exception ValueError OSError Path", "#", NULL, NULL, "\"'", false},
    [L_JSON]   = {"JSON", "true false null", "", NULL, NULL, NULL, "\"", true},
    [L_HTML]   = {"HTML", "", "", NULL, "<!--", "-->", "\"", false},
    [L_CSS]    = {"CSS", "@media @import @font-face @keyframes @supports !important inherit initial auto none", "", NULL, "/*", "*/", "\"'", true},
    [L_YAML]   = {"YAML", "true false null yes no on off", "", "#", NULL, NULL, "\"'", false},
    [L_INI]    = {"Settings", "true false", "", "#", NULL, NULL, "\"'", false},
    [L_SHELL]  = {"Shell", "if then else elif fi for while do done case esac in function return exit set export local cd echo exec test shift break continue", "", "#", NULL, NULL, "\"'", false},
    [L_SQL]    = {"SQL", "SELECT FROM WHERE INSERT INTO VALUES UPDATE SET DELETE CREATE TABLE INDEX DROP ALTER PRIMARY KEY FOREIGN REFERENCES NOT NULL UNIQUE DEFAULT IF EXISTS AND OR ORDER BY GROUP LIMIT OFFSET JOIN ON AS DESC ASC", "VARCHAR NVARCHAR TEXT MEDIUMTEXT INTEGER INT BIGINT SMALLINT DOUBLE PRECISION FLOAT BOOLEAN DATE TIMESTAMP CHARSET", "--", "/*", "*/", "'", false},
    [L_MARKDOWN] = {"Markdown", "", "", NULL, NULL, NULL, "", false},
    [L_DOCKER] = {"Dockerfile", "FROM AS RUN CMD COPY ADD WORKDIR ENV EXPOSE ENTRYPOINT ARG LABEL USER VOLUME HEALTHCHECK", "", "#", NULL, NULL, "\"", false},
    [L_BATCH]  = {"Batch", "@echo echo off on if not exist set setlocal exit call where rem cd pushd popd mkdir", "", "rem ", NULL, NULL, "\"", false},
};
SynLang syn_for_path(const char *path) {
    static const struct { const char *ext; SynLang l; } map[] = {{"c", L_C}, {"h", L_C}, {"cpp", L_CPP}, {"hpp", L_CPP}, {"java", L_JAVA}, {"js", L_JS}, {"cjs", L_JS}, {"mjs", L_JS}, {"ts", L_TS}, {"go", L_GO}, {"rs", L_RUST}, {"php", L_PHP}, {"py", L_PYTHON}, {"json", L_JSON}, {"webmanifest", L_JSON}, {"html", L_HTML}, {"xml", L_HTML}, {"svg", L_HTML}, {"css", L_CSS}, {"yml", L_YAML}, {"yaml", L_YAML}, {"toml", L_INI}, {"ini", L_INI}, {"env", L_INI}, {"desktop", L_INI}, {"sh", L_SHELL}, {"sql", L_SQL}, {"md", L_MARKDOWN}, {"bat", L_BATCH}, {"mod", L_GO}, {"txt", L_PLAIN}};
    const char *b = path_base(path), *e = path_ext(path);
    if (str_eq(b, "Dockerfile")) return L_DOCKER;
    if (str_eq(b, "CMakeLists.txt")) return L_SHELL;
    if (str_eq(b, ".env") || str_eq(b, ".editorconfig")) return L_INI;
    for (int i = 0; i < COUNT(map); i++) if (str_ieq(map[i].ext, e)) return map[i].l;
    return L_PLAIN;
}
bool syn_is_word(char c) { return (u8)c >= 128 || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

static bool in_list(const char *list, const char *w, int n, bool nocase) {
    for (const char *p = list; *p;) {
        int k = (int)strcspn(p, " ");
        if (k == n && (nocase ? !strncasecmp(p, w, (size_t)n) : !memcmp(p, w, (size_t)n))) return true;
        p += k; while (*p == ' ') p++;
    }
    return false;
}
/* States between lines: 0 none, 1 block comment, 2 inside an HTML tag, 3 back-tick string,
 * 4 """ string, 5 ''' string, 6 fenced code in Markdown, 7 C++ raw string. */
enum { ST_NONE, ST_BLOCK, ST_TAG, ST_TICK, ST_TRI2, ST_TRI1, ST_FENCE, ST_RAW };
static bool at(const char *s, int n, int i, const char *t) { int k = (int)strlen(t); return i + k <= n && !memcmp(s + i, t, (size_t)k); }
static int paint(u8 *k, int from, int to, TokenKind v) { memset(k + from, v, (size_t)(to - from)); return to; }

/* In JavaScript a slash starts a regular expression unless a value stands before it. */
static bool regex_may_start(const char *s, int i, const u8 *k) {
    int j = i - 1;
    while (j >= 0 && (s[j] == ' ' || s[j] == '\t')) j--;
    if (j < 0 || k[j] == SY_KEYWORD) return true;
    return !syn_is_word(s[j]) && s[j] != ')' && s[j] != ']' && s[j] != '}' && k[j] != SY_STRING;
}
static int markdown_line(int st, const char *s, int n, u8 *k) {
    bool fence = at(s, n, 0, "```");
    if (st == ST_FENCE || fence) { paint(k, 0, n, fence ? SY_COMMENT : SY_STRING); return (st == ST_FENCE) != fence ? ST_FENCE : ST_NONE; }
    if (n && s[0] == '#') { paint(k, 0, n, SY_KEYWORD); return 0; }
    for (int i = 0; i < n;) {
        if (s[i] == '`') { int e = i + 1; while (e < n && s[e] != '`') e++; i = paint(k, i, MIN(e + 1, n), SY_STRING); }
        else if (at(s, n, i, "**")) { int e = i + 2; while (e < n && !at(s, n, e, "**")) e++; i = paint(k, i, MIN(e + 2, n), SY_TYPE); }
        else if (s[i] == '|' || (i == 0 && (s[i] == '-' || s[i] == '>'))) k[i++] = SY_PUNCT;
        else i++;
    }
    return 0;
}
static int html_line(int st, const char *s, int n, u8 *k) {
    int i = 0;
    while (i < n) {
        if (st == ST_BLOCK) { int e = i; while (e < n && !at(s, n, e, "-->")) e++; if (e < n) { e += 3; st = 0; } i = paint(k, i, e, SY_COMMENT); continue; }
        if (st == ST_TAG) {
            if (s[i] == '>' || at(s, n, i, "/>")) { int e = i + (s[i] == '>' ? 1 : 2); i = paint(k, i, e, SY_TAG); st = 0; }
            else if (s[i] == '"' || s[i] == '\'') { int e = i + 1; while (e < n && s[e] != s[i]) e++; i = paint(k, i, MIN(e + 1, n), SY_STRING); }
            else { k[i] = syn_is_word(s[i]) || s[i] == '-' || s[i] == ':' ? SY_FUNC : SY_PUNCT; i++; }
            continue;
        }
        if (at(s, n, i, "<!--")) { st = ST_BLOCK; continue; }
        if (s[i] == '<' && i + 1 < n && (syn_is_word(s[i + 1]) || s[i + 1] == '/' || s[i + 1] == '!')) { int e = i + 1; while (e < n && (syn_is_word(s[e]) || s[e] == '/' || s[e] == '!' || s[e] == '-')) e++; i = paint(k, i, e, SY_TAG); st = ST_TAG; continue; }
        if (s[i] == '&') { int e = i; while (e < n && s[e] != ';' && s[e] != ' ') e++; if (e < n && s[e] == ';') { i = paint(k, i, e + 1, SY_NUMBER); continue; } }
        i++;
    }
    return st;
}
int syn_line(SynLang l, int st, const char *s, int n, u8 *k) {
    const SynInfo *L = &SYN[l];
    memset(k, SY_TEXT, (size_t)n);
    if (l == L_PLAIN) return 0;
    if (l == L_MARKDOWN) return markdown_line(st, s, n, k);
    if (l == L_HTML) return html_line(st, s, n, k);
    int i = 0;
    while (i < n) {
        char c = s[i];
        if (st == ST_BLOCK) { int e = i; while (e < n && !at(s, n, e, L->block_close)) e++; if (e < n) { e += (int)strlen(L->block_close); st = 0; } i = paint(k, i, e, SY_COMMENT); continue; }
        if (st == ST_TICK) { int e = i; while (e < n && s[e] != '`') e += s[e] == '\\' && l != L_GO ? 2 : 1; if (e < n) { e++; st = 0; } i = paint(k, i, MIN(e, n), SY_STRING); continue; }
        if (st == ST_TRI1 || st == ST_TRI2) { const char *q = st == ST_TRI2 ? "\"\"\"" : "'''"; int e = i; while (e < n && !at(s, n, e, q)) e++; if (e < n) { e += 3; st = 0; } i = paint(k, i, e, SY_STRING); continue; }
        if (c == ' ' || c == '\t') { i++; continue; }
        if (L->block_open && at(s, n, i, L->block_open)) { st = ST_BLOCK; continue; }
        bool hash_ok = !L->line_comment || L->line_comment[0] != '#' || i == 0 || s[i - 1] == ' ' || s[i - 1] == '\t' || l == L_PYTHON;
        if ((L->line_comment && at(s, n, i, L->line_comment) && hash_ok) || (l == L_PHP && c == '#' && !at(s, n, i, "#[")) || (l == L_INI && c == ';' && i == 0)) return paint(k, i, n, SY_COMMENT), st;
        if (l == L_PYTHON && (at(s, n, i, "\"\"\"") || at(s, n, i, "'''"))) { st = c == '"' ? ST_TRI2 : ST_TRI1; i = paint(k, i, i + 3, SY_STRING); continue; }
        if (st == ST_RAW) { int e = i; while (e < n && !at(s, n, e, ")\"")) e++; if (e < n) { e += 2; st = 0; } i = paint(k, i, e, SY_STRING); continue; }
        if (l == L_CPP && at(s, n, i, "R\"(")) { i = paint(k, i, i + 3, SY_STRING); st = ST_RAW; continue; }
        if (c == '/' && (l == L_JS || l == L_TS) && regex_may_start(s, i, k)) {
            int e = i + 1; bool set = false;                       /* a / inside [...] does not end the pattern */
            while (e < n && (s[e] != '/' || set)) { if (s[e] == '[') set = true; else if (s[e] == ']') set = false; e += s[e] == '\\' ? 2 : 1; }
            if (e < n) { e++; while (e < n && syn_is_word(s[e])) e++; i = paint(k, i, e, SY_STRING); continue; }
        }
        if (c == '`' && strchr(L->quotes, '`')) { k[i++] = SY_STRING; st = ST_TICK; continue; }
        if (c && strchr(L->quotes, c)) {
            int e = i + 1;
            while (e < n && s[e] != c) e += s[e] == '\\' && l != L_SQL && !(l == L_SHELL && c == '\'') ? 2 : 1;
            e = MIN(e + 1, n);
            bool key = false;
            if (l == L_JSON) { int q = e; while (q < n && s[q] == ' ') q++; key = q < n && s[q] == ':'; }
            i = paint(k, i, e, key ? SY_FUNC : SY_STRING);
            continue;
        }
        if (l == L_RUST && c == '\'') {                          /* a character, or a lifetime such as 'a */
            int e = i + 1; if (e < n && s[e] == '\\') e++; if (e < n) e = utf8_next(s, e, n);
            if (e < n && s[e] == '\'') i = paint(k, i, e + 1, SY_STRING); else { int q = i + 1; while (q < n && syn_is_word(s[q])) q++; i = paint(k, i, q, SY_TYPE); }
            continue;
        }
        if (c >= '0' && c <= '9') { int e = i; while (e < n && (syn_is_word(s[e]) || (s[e] == '.' && e + 1 < n && s[e + 1] >= '0' && s[e + 1] <= '9'))) e++; i = paint(k, i, e, SY_NUMBER); continue; }
        if (l == L_CSS && c == '#') { int e = i + 1; while (e < n && syn_is_word(s[e])) e++; i = paint(k, i, e, SY_NUMBER); continue; }
        if (syn_is_word(c) || c == '#' || c == '@' || c == '$' || at(s, n, i, "<?php") || (l == L_CSS && (c == '-' || c == '.' || c == '!'))) {
            int e = i + 1;
            if (c == '<') e = i + 5; else while (e < n && (syn_is_word(s[e]) || ((l == L_CSS || l == L_YAML) && s[e] == '-'))) e++;
            TokenKind t = SY_TEXT;
            int q = e; while (q < n && s[q] == ' ') q++;
            bool nocase = l == L_SQL || l == L_BATCH;
            if (in_list(L->keywords, s + i, e - i, nocase)) t = SY_KEYWORD;
            else if (in_list(L->types, s + i, e - i, nocase)) t = SY_TYPE;
            else if ((l == L_YAML || l == L_INI || l == L_CSS) && q < n && (s[q] == ':' || (s[q] == '=' && l == L_INI))) t = SY_FUNC;
            else if (l == L_CSS && (c == '.' || c == '-')) t = SY_TYPE;
            else if (l != L_CSS && l != L_YAML && q < n && s[q] == '(') t = SY_FUNC;
            else if ((l == L_CPP || l == L_JAVA || l == L_TS || l == L_JS || l == L_RUST || l == L_GO || l == L_C) && c >= 'A' && c <= 'Z' && e - i > 1 && s[i + 1] >= 'a') t = SY_TYPE;
            else if (c == '$') t = SY_TAG;
            else if (c == '@') t = SY_TAG;
            i = paint(k, i, e, t);
            continue;
        }
        k[i++] = SY_PUNCT;
    }
    return st;
}
