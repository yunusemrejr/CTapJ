/* gen.c - value tree, manifest interpreter and ZIP packaging. */
#include "gen.h"
#include "catalog.h"
#include "codec.h"
#include "json.h"
#include "tmpl.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

Color brand_surface(const Project *p) { return col_mix(p->bg, p->fg, .045f); }
Color brand_line(const Project *p)    { return col_mix(p->bg, p->fg, .15f); }
Color brand_muted(const Project *p)   { return col_mix(p->fg, p->bg, .32f); }
static const char *hex(Color c) { return tf("#%06x", c & 0xFFFFFF); }
static const char *rgb(Color c) { return tf("%u;%u;%u", COL_R(c), COL_G(c), COL_B(c)); }

/* "first_name" -> "First name" */
static const char *humanize(const char *s) {
    char *o = (char *)(uintptr_t)tf("%s", s);
    for (char *q = o; *q; q++) if (*q == '_' || *q == '-') *q = ' ';
    if (*o >= 'a' && *o <= 'z') *o = (char)(*o - 32);
    return o;
}
/* Names the user typed become functions, options and columns, so no two may be the same.
 * The second "greet" turns into "greet-2". With camel set, names that differ only in their
 * separators count as equal too, because Go and Java write command_3 as command3. */
typedef struct { const char *v[256]; int n; } Names;
static const char *name_once(Names *u, const char *want, const char *sep, bool camel) {
    const char *name = want, *key;
    for (int k = 2;; k++) {
        bool taken = false;
        key = camel ? to_camel(name) : name;
        for (int i = 0; i < u->n; i++) taken |= str_eq(u->v[i], key);
        if (!taken) break;
        name = tf("%s%s%d", want, sep, k);
    }
    if (u->n < COUNT(u->v)) u->v[u->n++] = key;
    return name;
}
static const char *param_type(const char *t) {                     /* the type of a custom command's value is free text */
    static const char *const known[] = {"long", "file", "dir", "yesno"};
    for (int i = 0; i < COUNT(known); i++) if (str_eq(t, known[i])) return known[i];
    return str_starts(t, "choice:") ? "choice" : "text";
}
static void add_params(Val *c, const char *lines) {
    Val *ps = val_list(c, "params");
    Names used = {{"help"}, 1};                                     /* --help belongs to the program */
    LineIter it = {lines};
    for (const char *l; (l = next_line(&it));) {
        if (!*part(l, 0)) continue;
        Val *v = val_item(ps);
        const char *type = part(l, 2);
        bool choice = str_starts(type, "choice:");
        val_set(v, "name", name_once(&used, to_snake(part(l, 0)), "_", false)); val_set(v, "label", *part(l, 1) ? part(l, 1) : humanize(part(l, 0)));
        val_set(v, "type", param_type(type)); val_set(v, "default", part(l, 3));
        val_flag(v, "long", str_eq(type, "long")); val_set(v, "choice_list", choice ? type + 7 : "");
        Buf cq = {0};                                              /* "a", "b": the same list as quoted literals */
        for (const char *q = choice ? type + 7 : ""; *q;) { size_t n = strcspn(q, ","); if (cq.n) buf_puts(&cq, ", "); json_quote(&cq, q, n); q += n + (q[n] == ','); }
        val_set(v, "choice_quoted", cq.p ? cq.p : ""); buf_free(&cq);
        Val *cs = val_list(v, "choices");
        for (const char *q = choice ? type + 7 : ""; *q;) { size_t n = strcspn(q, ","); val_set(val_item(cs), "v", tf("%.*s", (int)n, q)); q += n + (q[n] == ','); }
    }
}
static void ability_params(Val *c, int a) {
    Buf b = {0};
    for (int i = 0; i < COUNT(ABILITIES[a].params) && ABILITIES[a].params[i]; i++) buf_printf(&b, "%s\n", ABILITIES[a].params[i]);
    add_params(c, b.p ? b.p : "");
    buf_free(&b);
}
/* Go convention: initialisms are written in capitals (jsonToYAML, httpRequest). */
static const char *go_name(const char *id) {
    static const char *const fix[][2] = {{"Yaml", "YAML"}, {"Html", "HTML"}, {"ToJson", "ToJSON"}, {"ToCsv", "ToCSV"}};
    char *s = (char *)(uintptr_t)to_camel(id);
    for (int i = 0; i < COUNT(fix); i++) { char *q = strstr(s, fix[i][0]); if (q) memcpy(q, fix[i][1], strlen(fix[i][1])); }
    return s;
}
/* A value called "help" is renamed by add_params(), so {help} in the output text has to follow. */
static const char *output_text(const Block *b) {
    LineIter it = {b->items};
    bool help = false;
    for (const char *l; (l = next_line(&it));) help |= *part(l, 0) && str_eq(to_snake(part(l, 0)), "help");
    if (!help) return b->link;
    Buf o = {0};
    for (const char *s = b->link; *s;) if (str_starts(s, "{help}")) { buf_puts(&o, "{help_2}"); s += 6; } else buf_putc(&o, *s++);
    const char *r = tf("%s", o.p ? o.p : "");
    buf_free(&o);
    return r;
}
/* One callable function of the generated core module. */
typedef struct { Val *list; bool seen[MAX_ABIL]; Names ids, names; } Cmds;
static void add_cmd(Cmds *cs, const Block *b, const char *ability) {
    int a = ability_index(ability);
    if (a >= 0) {
        if (cs->seen[a]) return;
        cs->seen[a] = true;
        Val *c = val_item(cs->list);
        bool cmd = b && b->type == B_COMMAND;
        val_set(c, "id", ABILITIES[a].id); val_set(c, "name", name_once(&cs->names, cmd && b->name[0] ? to_slug(b->name) : to_slug(ABILITIES[a].id), "-", false));
        val_set(c, "title", cmd ? b->title : ABILITIES[a].name); val_set(c, "help", cmd ? b->text : ABILITIES[a].blurb);
        val_set(c, "go_fn", go_name(ABILITIES[a].id)); val_set(c, "custom", ""); val_set(c, "template", ""); val_set(c, "group", ABILITIES[a].group); val_flag(c, "local", ABILITIES[a].local);
        ability_params(c, a);
    } else if (b && str_eq(ability, "custom")) {
        Val *c = val_item(cs->list);
        const char *nm = b->name[0] ? b->name : b->title, *id = name_once(&cs->ids, tf("custom_%s", to_snake(nm)), "_", true);
        val_set(c, "id", id); val_set(c, "name", name_once(&cs->names, to_slug(nm), "-", false)); val_set(c, "title", b->title); val_set(c, "help", b->text);
        val_set(c, "go_fn", to_camel(id)); val_set(c, "custom", "1"); val_set(c, "template", output_text(b)); val_set(c, "group", "Custom"); val_set(c, "local", "");
        add_params(c, b->items);
    }
}
static const char *widget_id(int t) {
    static const char *const n[] = {"heading", "label", "input", "area", "select", "check", "button", "picture", "line", "panel"};
    return n[t - B_HEADING];
}
static const char *web_id(int t) {
    static const char *const n[] = {"hero", "features", "text", "image", "stats", "pricing", "quote", "faq", "cta", "list", "form", "auth", "tool", "html"};
    return n[t];
}
static void add_fields(Val *c, const Collection *k, int dbi) {
    const char *db = DBS[dbi].id;
    Val *fs = val_list(c, "fields");
    Names used = {{"id", "parent_id", "user_id", "author", "created_at"}, 5};      /* every table has these */
    for (int i = 0; i < k->nf; i++) {
        const Field *f = &k->f[i]; Val *v = val_item(fs);
        bool ms = str_eq(db, "mssql"), my = str_eq(db, "mysql") || str_eq(db, "mariadb");
        const char *col = to_snake(f->name);
        if (db_reserved(dbi, col)) col = tf("%s_value", col);         /* a column called "order" is a syntax error */
        val_set(v, "name", name_once(&used, col, "_", false)); val_set(v, "label", humanize(to_snake(f->name))); val_set(v, "type", FIELD_IDS[f->type]); val_flag(v, "required", f->required);
        val_flag(v, "is_number", f->type == FT_NUMBER); val_flag(v, "is_bool", f->type == FT_BOOL); val_flag(v, "is_text", f->type != FT_NUMBER && f->type != FT_BOOL);
        val_set(v, "sql", f->type == FT_LONG ? (ms ? "NVARCHAR(MAX)" : my ? "MEDIUMTEXT" : "TEXT") : f->type == FT_NUMBER ? (my ? "DOUBLE" : ms ? "FLOAT" : "DOUBLE PRECISION") : f->type == FT_BOOL ? "SMALLINT" : ms ? "NVARCHAR(500)" : "VARCHAR(500)");
        val_set(v, "input", f->type == FT_NUMBER ? "number" : f->type == FT_DATE ? "date" : f->type == FT_EMAIL ? "email" : f->type == FT_URL ? "url" : "text");
    }
}
/* A forum or a contact form needs accounts even when "Login and signup" was not ticked: every
 * page then links to /login. Whichever of the two pages the design lacks is written anyway. */
static void add_auth_pages(Val *r, const Project *p) {
    static const char *const text[2][4] = {{"login", "Log in", "Welcome back", ""}, {"signup", "Sign up", "Create your account", "The first account becomes the administrator."}};
    Val *pages = val_list(r, "auth_pages");
    for (int i = 0; i < 2; i++) {
        bool drawn = false;
        for (int g = 0; g < p->npages; g++) drawn |= str_eq(p->pages[g].slug, text[i][0]);
        if (drawn) continue;
        Val *v = val_item(pages);
        val_set(v, "slug", text[i][0]); val_set(v, "title", text[i][1]); val_flag(v, "home", false);
        Val *b = val_item(val_list(v, "blocks"));
        val_set(b, "type", "auth"); val_set(b, "bind", text[i][0]); val_set(b, "tone", "plain"); val_set(b, "title", text[i][2]); val_set(b, "text", text[i][3]); val_set(b, "button", text[i][1]);
    }
}
static void add_collection(Val *c, const Project *p, const Collection *k) {
    static const char *const acc[] = {"public", "user", "owner", "admin"};
    val_set(c, "name", k->name); val_set(c, "label", k->label); val_set(c, "parent", k->parent); val_set(c, "read", acc[k->read]); val_set(c, "create", acc[k->create]);
    val_int(c, "read_n", k->read); val_int(c, "create_n", k->create); val_int(c, "nf", k->nf);
    add_fields(c, k, p->db);
    Val *ch = val_list(c, "children");
    for (int i = 0; i < p->ncoll; i++) if (str_eq(p->coll[i].parent, k->name)) { Val *v = val_item(ch); val_set(v, "name", p->coll[i].name); val_set(v, "label", p->coll[i].label); }
}

/* The name of the program and its package. A few words belong to the build tools themselves. */
static const char *program_name(const Project *p) {
    const char *taken = p->lang == LANG_GO ? " all cmd std tool work " : p->lang == LANG_RUST ? " build deps examples incremental " : "", *slug = to_slug(p->name);
    return strstr(taken, tf(" %s ", slug)) ? tf("%s-app", slug) : slug;
}
/* "1.0" or "v2" as the three numbers that Cargo, npm and CMake insist on. With suffix set a
 * pre-release such as "-beta.2" stays: package files allow it, CMake does not. */
static const char *version_numbers(const char *v, bool suffix) {
    unsigned n[3] = {0};
    v += strcspn(v, "0123456789");
    for (int i = 0; i < 3 && *v >= '0' && *v <= '9'; i++) {
        for (; *v >= '0' && *v <= '9'; v++) n[i] = n[i] < 100000000 ? n[i] * 10 + (unsigned)(*v - '0') : n[i];
        if (i < 2 && v[0] == '.' && v[1] >= '0' && v[1] <= '9') v++; else break;
    }
    size_t rest = strspn(v, "-.0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz");
    bool keep = suffix && v[0] == '-' && v[1] && v[1] != '.' && !v[rest] && v[rest - 1] != '.' && !strstr(v, "..");
    return tf("%u.%u.%u%s", n[0], n[1], n[2], keep ? v : "");
}
static Val *build_values(Project *p) {
    Val *r = val_map();
    time_t now = time(NULL);
    val_set(r, "app.name", p->name); val_set(r, "app.tagline", p->tagline); val_set(r, "app.about", p->about); val_set(r, "app.author", p->author[0] ? p->author : p->name);
    val_set(r, "app.email", p->email); val_set(r, "app.website", p->website); val_set(r, "app.version", p->version[0] ? p->version : "1.0.0"); val_set(r, "app.id", p->app_id);
    val_set(r, "app.license", LICENSES[p->license]); val_int(r, "app.year", 1900 + localtime(&now)->tm_year); val_set(r, "app.slug", program_name(p)); val_set(r, "app.pkg", to_snake(p->name)); val_set(r, "app.class", to_pascal(p->name));
    val_set(r, "app.semver", version_numbers(p->version[0] ? p->version : "1.0.0", true)); val_set(r, "app.version_numbers", version_numbers(p->version[0] ? p->version : "1.0.0", false));
    val_set(r, "ctapj.version", CTAPJ_VERSION);
    /* A PHP "desktop app" has no maintained native toolkit, so it uses the local web window. */
    bool php_gui = p->kind == KIND_GUI && p->lang == LANG_PHP, web = p->kind == KIND_WEB || p->kind == KIND_MULTI || php_gui, local = p->kind == KIND_MULTI || php_gui;
    for (int i = 0; i < KIND_COUNT; i++) val_flag(r, tf("kind.%s", KINDS[i].id), p->kind == i);
    val_set(r, "kind", KINDS[p->kind].id); val_set(r, "kind.name", KINDS[p->kind].name); val_flag(r, "web", web); val_flag(r, "local", local); val_flag(r, "gui", p->kind == KIND_GUI && !php_gui); val_flag(r, "term", p->kind == KIND_CLI || p->kind == KIND_TUI);
    for (int i = 0; i < LANG_COUNT; i++) val_flag(r, tf("lang.%s", LANGS[i].id), p->lang == i);
    const LangInfo *L = &LANGS[p->lang];
    val_set(r, "lang", L->id); val_set(r, "lang.name", L->name); val_set(r, "lang.ver", L->v[p->lang_ver].ver); val_set(r, "lang.needs", L->needs); val_set(r, "src", L->ext); val_flag(r, "node", p->lang == LANG_JS || p->lang == LANG_TS);
    val_flag(r, "native", p->lang == LANG_C || p->lang == LANG_CPP || p->lang == LANG_GO || p->lang == LANG_RUST);
    bool auth = uses_auth(p), data = uses_data(p) || auth;       /* accounts need storage even without other records */
    bool sql = data && p->db != DB_FILE;
    for (int i = 0; i < DB_COUNT; i++) val_flag(r, tf("db.%s", DBS[i].id), data && p->db == i);
    val_set(r, "db", data ? DBS[p->db].id : "none"); val_set(r, "db.name", DBS[p->db].name); val_set(r, "db.ver", DBS[p->db].v[p->db_ver].ver); val_flag(r, "db.sql", sql); val_flag(r, "db.server", sql && p->db != DB_SQLITE); val_flag(r, "db.my", sql && (p->db == DB_MYSQL || p->db == DB_MARIADB));
    val_flag(r, "db.odbc", sql && p->db != DB_SQLITE && (p->lang == LANG_C || p->lang == LANG_CPP));
    val_set(r, "db.host", p->db_host); val_int(r, "db.port", p->db_port); val_set(r, "db.database", p->db_name); val_set(r, "db.user", p->db_user);
    val_set(r, "cfg", CFG_IDS[p->cfg]); val_set(r, "cfg.file", CFG_FILES[p->cfg]); val_set(r, "cfg.name", CFG_NAMES[p->cfg]);
    for (int i = 0; i < CFG_COUNT; i++) val_flag(r, tf("cfg.%s", CFG_IDS[i]), p->cfg == i);
    for (int i = 0; i < TGT_COUNT; i++) val_flag(r, tf("target.%s", TARGET_IDS[i]), p->targets >> i & 1);
    val_flag(r, "target.linux", p->targets & 3); val_flag(r, "target.mac", p->targets & 12); val_flag(r, "target.win", p->targets & 48);
    Val *tg = val_list(r, "targets");
    static const char *const runner[] = {"ubuntu-latest", "ubuntu-24.04-arm", "macos-15-intel", "macos-latest", "windows-latest", "windows-11-arm"}, *const goos[] = {"linux", "linux", "darwin", "darwin", "windows", "windows"}, *const triple[] = {"x86_64-unknown-linux-gnu", "aarch64-unknown-linux-gnu", "x86_64-apple-darwin", "aarch64-apple-darwin", "x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc"};
    for (int i = 0; i < TGT_COUNT; i++) if (p->targets >> i & 1) { Val *v = val_item(tg); val_set(v, "id", to_slug(TARGET_IDS[i])); val_set(v, "name", TARGET_NAMES[i]); val_set(v, "runner", runner[i]); val_set(v, "goos", goos[i]); val_set(v, "goarch", i & 1 ? "arm64" : "amd64"); val_set(v, "triple", triple[i]); val_set(v, "ext", i >= 4 ? ".exe" : ""); }
    val_flag(r, "opt.docker", (p->opts & OPT_DOCKER) && p->kind == KIND_WEB); val_flag(r, "opt.ci", p->opts & OPT_CI); val_flag(r, "opt.webfonts", p->opts & OPT_WEBFONTS); val_flag(r, "opt.launcher", p->opts & OPT_LAUNCHER);
    val_set(r, "brand.primary", hex(p->primary)); val_set(r, "brand.accent", hex(p->accent)); val_set(r, "brand.bg", hex(p->bg)); val_set(r, "brand.fg", hex(p->fg)); val_set(r, "brand.on_primary", hex(col_on(p->primary))); val_set(r, "brand.on_accent", hex(col_on(p->accent)));
    val_set(r, "brand.surface", hex(brand_surface(p))); val_set(r, "brand.line", hex(brand_line(p))); val_set(r, "brand.muted", hex(brand_muted(p))); val_flag(r, "brand.dark", col_luma(p->bg) < .5f);
    val_set(r, "brand.primary_rgb", rgb(p->primary)); val_set(r, "brand.accent_rgb", rgb(p->accent)); val_set(r, "brand.on_primary_rgb", rgb(col_on(p->primary)));
    const struct { const char *k; Color c; } bare[] = {{"primary", p->primary}, {"on_primary", col_on(p->primary)}, {"accent", p->accent}, {"bg", p->bg}, {"fg", p->fg}, {"surface", brand_surface(p)}, {"line", brand_line(p)}, {"muted", brand_muted(p)}};
    for (int i = 0; i < COUNT(bare); i++) val_set(r, tf("brand.%s_hex", bare[i].k), hex(bare[i].c) + 1);
    val_int(r, "brand.radius", p->radius);
    static const char *const fb[] = {"system-ui, sans-serif", "Georgia, serif", "system-ui, sans-serif", "ui-monospace, monospace", "Impact, system-ui, sans-serif"};
    const char *names[2] = {p->font_head, p->font_body}, *keys[2] = {"head", "body"}; Buf url = {0};
    for (int i = 0; i < 2; i++) {
        int f = font_index(names[i]);
        val_set(r, tf("brand.font_%s", keys[i]), names[i]); val_set(r, tf("brand.stack_%s", keys[i]), tf("\"%s\", %s", names[i], fb[f >= 0 ? FONTS[f].cls : FC_SANS]));
        if ((i == 0 || !str_eq(names[0], names[1])) && f >= 0 && FONTS[f].web) { buf_puts(&url, "&family="); for (const char *q = names[i]; *q; q++) buf_putc(&url, *q == ' ' ? '+' : *q); buf_puts(&url, i ? ":wght@400;600" : ":wght@400;700"); }
    }
    val_set(r, "brand.font_url", url.p ? url.p : ""); buf_free(&url);
    val_int(r, "port", p->port); val_int(r, "win.w", p->win_w); val_int(r, "win.h", p->win_h); val_int(r, "win.side", p->npages > 1 ? 200 : 0);
    val_flag(r, "data", data); val_flag(r, "auth", auth); val_flag(r, "admin", auth);      /* the first account is an administrator, so it gets the panel */
    if (auth) add_auth_pages(r, p);

    Val *cl = val_list(r, "collections");
    for (int i = 0; i < p->ncoll; i++) add_collection(val_item(cl), p, &p->coll[i]);
    Cmds cmds = {.list = val_list(r, "cmds"), .names = {{"help"}, 1}};
    Val *pages = val_list(r, "pages");
    for (int g = 0; g < p->npages; g++) {
        Val *v = val_item(pages);
        val_set(v, "title", p->pages[g].title); val_set(v, "slug", p->pages[g].slug); val_flag(v, "nav", p->pages[g].nav); val_flag(v, "home", g == 0); val_set(v, "url", g ? tf("/%s", p->pages[g].slug) : "/");
        if (p->kind == KIND_GUI) val_set(v, "slug", to_snake(p->pages[g].title));
        Val *bl = val_list(v, "blocks");
        for (int i = 0; i < p->nblocks; i++) {
            Block *b = &p->blocks[i];
            if (b->page != g) continue;
            Val *w = val_item(bl);
            val_set(w, "type", b->type == B_COMMAND ? "command" : IS_WEB_BLOCK(b->type) ? web_id(b->type) : widget_id(b->type));
            val_int(w, "id", (int)b->id); val_set(w, "title", b->title); val_set(w, "text", b->text); val_set(w, "button", b->button); val_set(w, "link", b->link[0] ? b->link : "#"); val_set(w, "bind", b->bind);
            val_set(w, "tone", b->tone == 2 ? "brand" : b->tone == 1 ? "tint" : "plain"); val_flag(w, "center", b->align == 1);
            val_set(w, "image", (b->type == B_IMAGE || b->type == B_HERO) && asset_find(p, b->items) ? b->items : "");
            Val *it = val_list(w, "items");
            LineIter li = {b->type == B_IMAGE || b->type == B_HERO ? "" : b->items};
            for (const char *l; (l = next_line(&li));) if (*l) { Val *q = val_item(it); val_set(q, "a", part(l, 0)); val_set(q, "b", part(l, 1)); val_set(q, "c", part(l, 2)); val_set(q, "v", l); }
            if (b->type == B_LIST || b->type == B_FORM) {
                Collection *k = coll_find(p, b->bind);
                static const Collection none = {.name = "missing", .label = "Missing"};
                add_collection(val_child(w, "coll"), p, k ? k : &none);
            }
            if (IS_WIDGET(b->type)) {
                const char *colon = strchr(b->bind, ':');
                char nm[32]; STR_SET(nm, b->name[0] ? to_snake(b->name) : tf("%s_%u", widget_id(b->type), b->id));
                val_set(w, "name", nm); val_set(w, "action", colon ? tf("%.*s", (int)(colon - b->bind), b->bind) : b->bind); val_set(w, "arg", !colon ? "" : str_starts(b->bind, "goto:") ? colon + 1 : to_snake(colon + 1));      /* screens go by their slug, fields by their name */
                val_int(w, "x", (int)b->x); val_int(w, "y", (int)b->y); val_int(w, "w", (int)b->w); val_int(w, "h", (int)b->h); val_flag(w, "gw", b->grow_w); val_flag(w, "gh", b->grow_h);
                val_flag(w, "is_input", b->type == B_INPUT || b->type == B_AREA || b->type == B_SELECT || b->type == B_CHECK); val_flag(w, "output", str_eq(nm, "output"));
                float cw = (float)p->win_w - (p->npages > 1 ? 200 : 0);
                val_set(w, "css", tf("left:%dpx;top:%dpx;%s%s", (int)b->x, (int)b->y, b->grow_w ? tf("width:calc(100%% - %dpx);", (int)(cw - b->w)) : tf("width:%dpx;", (int)b->w), b->grow_h ? tf("height:calc(100%% - %dpx)", (int)((float)p->win_h - b->h)) : tf("height:%dpx", (int)b->h)));
                val_int(w, "right", (int)(cw - b->w)); val_int(w, "bottom", (int)((float)p->win_h - b->h));     /* what a stretched side leaves free */
                Buf pv = {0};                                      /* the initial value as a Python literal */
                if (b->type == B_SELECT) { LineIter o = {b->items}; buf_putc(&pv, '['); for (const char *l; (l = next_line(&o));) { json_quote(&pv, l, strlen(l)); buf_puts(&pv, ", "); } buf_putc(&pv, ']'); }
                else if (b->type == B_BUTTON) buf_puts(&pv, b->tone == 2 ? "\"brand\"" : "\"\"");
                else json_quote(&pv, b->text, strlen(b->text));
                val_set(w, "py_value", pv.p); buf_free(&pv);
                val_set(w, "init", b->type == B_BUTTON ? (b->tone == 2 ? "brand" : "") : b->text);          /* initial value; for buttons the emphasis */
                Buf ol = {0};                                      /* options as "a", "b": valid in every C-like language */
                if (b->type == B_SELECT) { LineIter o = {b->items}; for (const char *l; (l = next_line(&o));) { if (ol.n) buf_puts(&ol, ", "); json_quote(&ol, l, strlen(l)); } }
                val_set(w, "option_list", ol.p ? ol.p : ""); buf_free(&ol);
                if (colon && str_starts(b->bind, "run:")) add_cmd(&cmds, NULL, colon + 1);
            }
            if (b->type == B_COMMAND) add_cmd(&cmds, b, b->bind);
            if (b->type == B_TOOL) {
                int a = ability_index(b->bind);
                add_cmd(&cmds, b, b->bind);
                if (a >= 0) ability_params(w, a); else add_params(w, "");
            } else if (b->type != B_COMMAND) val_list(w, "params");
        }
    }
    /* A terminal app is its commands. Without any it gets one example instead of code that cannot run. */
    static const Block hello = {.type = B_COMMAND, .name = "hello", .title = "Say hello", .text = "An example to start from", .link = "Hello {name}!", .items = "name|Name|text|world"};
    if ((p->kind == KIND_CLI || p->kind == KIND_TUI) && !*val_get(r, "cmds")) add_cmd(&cmds, &hello, "custom");
    static const char *const needs[][2] = {
        {"json", "json_format json_to_yaml csv_to_json json_to_csv"}, {"csv", "csv_to_json json_to_csv csv_stats csv_filter csv_sort"},
        {"walk", "find_files search_text bulk_rename replace_in_files disk_usage"}, {"sha", "hash_file hash_text"}, {"b64", "base64_encode base64_decode"}, {"notes", "note_add note_list note_remove"}};
    for (int i = 0; i < NABILITIES; i++) val_flag(r, tf("use.%s", ABILITIES[i].id), cmds.seen[i]);
    for (int k = 0; k < COUNT(needs); k++) { bool on = false; for (int i = 0; i < NABILITIES; i++) on |= cmds.seen[i] && strstr(needs[k][1], ABILITIES[i].id); val_flag(r, tf("need.%s", needs[k][0]), on); }
    val_flag(r, "tools", web && *val_get(r, "cmds"));
    val_flag(r, "need.params", val_some(r, "cmds", "params"));                     /* some command takes values */
    return r;
}

/* ---- files -------------------------------------------------------------------------------------- */
void gen_free(FileSet *s) { for (int i = 0; i < s->n; i++) { free(s->f[i].path); buf_free(&s->f[i].data); } free(s->f); *s = (FileSet){0}; }
int gen_find(const FileSet *s, const char *path) { for (int i = 0; i < s->n; i++) if (str_eq(s->f[i].path, path)) return i; return -1; }
static GenFile *add_file(FileSet *s, const char *path) {
    int i = gen_find(s, path);
    if (i >= 0) { buf_free(&s->f[i].data); return &s->f[i]; }
    if (s->n == s->cap) { s->cap = s->cap ? s->cap * 2 : 64; s->f = xrealloc(s->f, (size_t)s->cap * sizeof *s->f); }
    s->f[s->n] = (GenFile){.path = xstrdup(path)};
    return &s->f[s->n++];
}
typedef struct { FileSet *out; const char *path, *tmpl; bool exec; } Job;
static void run_job(const Val *sc, void *ctx) {
    Job *j = ctx;
    Buf path = {0}, name = {0}, body = {0};
    tmpl_render_text(&path, j->path, sc); tmpl_render_text(&name, j->tmpl, sc);
    path.p[path.n - 1] = name.p[name.n - 1] = 0;                              /* rendering ends every line with \n */
    tmpl_render(&body, name.p, sc);
    size_t blank = 0;                                                         /* conditionals can leave blank lines at the top */
    while (blank < body.n && body.p[blank] == '\n') blank++;
    GenFile *f = add_file(j->out, path.p);
    f->exec = j->exec;
    if (body.n) buf_add(&f->data, body.p + blank, body.n - blank);
    buf_free(&path); buf_free(&name); buf_free(&body);
}
/* Manifest line:  output <- template [for x in list] [when test] [exec] */
static void run_manifest(FileSet *out, const Val *root) {
    LineIter it = {template_text("manifest")};
    for (const char *l; (l = next_line(&it));) {
        l += strspn(l, " ");
        const char *arrow = strstr(l, " <- ");
        if (*l == '#' || !arrow) continue;
        size_t pn = (size_t)(arrow - l);
        while (pn && l[pn - 1] == ' ') pn--;
        const char *t = arrow + 4 + strspn(arrow + 4, " "); size_t tn = strcspn(t, " ");
        const char *rest = t + tn, *when = strstr(rest, " when "), *loop = strstr(rest, " for "), *ex = strstr(rest, " exec");
        if (when && !tmpl_test(root, tf("%.*s", (int)(ex && ex > when ? ex - when - 6 : (long)strlen(when + 6)), when + 6))) continue;
        Job j = {out, tf("%.*s", (int)pn, l), tf("%.*s", (int)tn, t), ex != NULL};
        if (!loop) { run_job(root, &j); continue; }
        const char *var = loop + 5, *in = strstr(var, " in ");
        tmpl_each(root, tf("%.*s", (int)(in - var), var), tf("%.*s", (int)strcspn(in + 4, " "), in + 4), run_job, &j);
    }
}
Image gen_logo(Project *p, int size) {
    Asset *a = asset_find(p, p->logo);
    if (a) return image_square(&a->img, size, 0);
    Image im = {.w = size, .h = size, .px = xcalloc((size_t)size * (size_t)size, 4)};
    u32 *rgbx = xcalloc((size_t)size * (size_t)size, 4), *mask = xcalloc((size_t)size * (size_t)size, 4);
    float s = (float)size;
    Canvas c;
    canvas_begin(&c, mask, size, size, 1); fill_round(&c, rect(0, 0, s, s), s * .22f, RGB(0xFFFFFF));
    canvas_begin(&c, rgbx, size, size, 1); fill_rect(&c, rect(0, 0, s, s), p->primary);
    char ini[12] = ""; int n = 0, words = 0;
    bool start = true;
    for (const char *q = p->name, *e = q + strlen(q); q < e && words < 2;) { u32 cp; int k = utf8_decode(q, e, &cp); if (cp == ' ' || cp == '-') start = true; else if (start) { memcpy(ini + n, q, (size_t)k); n += k; words++; start = false; } q += k; }
    for (char *q = ini; *q; q++) if (*q >= 'a' && *q <= 'z') *q = (char)(*q - 32);
    Font *f = font_for(p->font_head, true);
    float fs = s * (words > 1 ? .44f : .56f), w = text_width(&c, f, fs, ini, -1);
    if (w > s * .8f) { fs *= s * .8f / w; w = s * .8f; }
    draw_label(&c, f, fs, rect((s - w) * .5f, 0, w + 2, s), ini, 0, col_on(p->primary));
    fill_rect(&c, rect(s * .3f, s * .8f, s * .4f, MAX(1.f, s * .045f)), p->accent);
    for (int i = 0; i < size * size; i++) im.px[i] = COL_G(mask[i]) << 24 | rgbx[i];
    free(rgbx); free(mask);
    return im;
}
static void add_png(FileSet *s, const char *path, const Image *im) { GenFile *f = add_file(s, path); f->binary = true; png_encode(&f->data, im); }

static int by_path(const void *a, const void *b) {                          /* files before folders, then alphabetical */
    const char *x = ((const GenFile *)a)->path, *y = ((const GenFile *)b)->path;
    while (*x && *x == *y) { x++; y++; }
    bool dx = strchr(x, '/') != NULL, dy = strchr(y, '/') != NULL;
    return dx != dy ? dx - dy : strcasecmp(x, y);
}
void gen_build(Project *p, FileSet *out) {
    gen_free(out);
    project_fix(p);
    Val *root = build_values(p);
    run_manifest(out, root);
    bool web = *val_get(root, "web"), electron = *val_get(root, "gui") && (p->lang == LANG_JS || p->lang == LANG_TS);
    const char *dir = web ? "public/" : electron ? "ui/" : "";
    Image big = gen_logo(p, 512), im = image_square(&big, 256, 0);
    bool term = p->kind == KIND_CLI || p->kind == KIND_TUI;
    if (!term) add_png(out, tf("%s%s", dir, web ? "logo.png" : "icon.png"), &im);
    if (web) { Image small = image_square(&big, 48, 0); add_png(out, "public/favicon.png", &small); add_png(out, "public/icon-512.png", &big); image_free(&small); }
    if (!web && !term && (p->targets & 48)) { GenFile *f = add_file(out, tf("%sicon.ico", dir)); f->binary = true; ico_encode(&f->data, &im); }
    image_free(&im); image_free(&big);
    for (int i = 0; i < p->nblocks; i++) {
        Block *b = &p->blocks[i];
        Asset *a = web && (b->type == B_IMAGE || b->type == B_HERO) ? asset_find(p, b->items) : NULL;
        if (a) { GenFile *f = add_file(out, tf("public/img/%s", a->name)); f->binary = true; buf_add(&f->data, a->data.p, a->data.n); }
    }
    for (int i = 0; i < p->nover; i++) {
        int k = gen_find(out, p->over[i].path);
        if (p->over[i].removed) { if (k >= 0) { free(out->f[k].path); buf_free(&out->f[k].data); out->f[k] = out->f[--out->n]; } continue; }
        GenFile *f = add_file(out, p->over[i].path);
        f->edited = true; f->binary = false;
        buf_add(&f->data, p->over[i].text, p->over[i].n);
    }
    for (int i = 0; i < out->n; i++) buf_reserve(&out->f[i].data, 0);
    qsort(out->f, (size_t)out->n, sizeof *out->f, by_path);
}
void gen_zip(const Project *p, const FileSet *s, Buf *out) {
    ZipWriter z;
    zip_begin(&z);
    const char *top = to_slug(p->name);
    for (int i = 0; i < s->n; i++) {
        const GenFile *f = &s->f[i];
        if (str_ends(f->path, ".bat")) {                                     /* cmd.exe wants CRLF line endings */
            Buf c = {0};
            for (size_t k = 0; k < f->data.n; k++) { if (f->data.p[k] == '\n' && (!k || f->data.p[k - 1] != '\r')) buf_putc(&c, '\r'); buf_putc(&c, f->data.p[k]); }
            zip_add(&z, tf("%s/%s", top, f->path), c.p, c.n, false);
            buf_free(&c);
        } else zip_add(&z, tf("%s/%s", top, f->path), f->data.p, f->data.n, f->exec);
    }
    Buf proj = {0};                                                          /* so the app can be opened and changed again later */
    project_write(p, &proj, true);
    zip_add(&z, tf("%s/%s.ctapj", top, top), proj.p, proj.n, false);
    buf_free(&proj);
    zip_end(&z);
    *out = z.out;
}
bool gen_write_dir(const FileSet *s, const char *dir) {
    for (int i = 0; i < s->n; i++) {
        if (!path_inside(s->f[i].path)) return false;
        const char *path = tf("%s/%s", dir, s->f[i].path);
        if (!make_dirs(tf("%.*s", (int)(path_base(path) - path - 1), path)) || !file_write(path, s->f[i].data.p, s->f[i].data.n)) return false;
        if (s->f[i].exec) chmod(path, 0755);
    }
    return true;
}
