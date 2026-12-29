/* cliopts.c - CTapJ without its window: list examples, generate from scripts, self-test. */
#include "cliopts.h"
#include "catalog.h"
#include "codec.h"
#include "gen.h"
#include "tmpl.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>

static const char USAGE[] =
    "CTapJ " CTAPJ_VERSION " - Choose. Tap. Jump in.\n"
    "a project by Yunus Emre Vurgun\n\n"
    "  ctapj [PROJECT.ctapj]                 open the window\n"
    "  ctapj --list                          show the examples and every name used below\n"
    "  ctapj --generate PROJECT OUT.zip      build an app from a saved project\n"
    "  ctapj --example N OUT [key=value...]  build example N; OUT is a .zip or a folder\n"
    "        keys: kind lang ver db dbver cfg name (for example: kind=web lang=python ver=3.13)\n"
    "        also: features=blog,contact   abilities=json_format,url_encode   or all, or none\n"
    "  ctapj --version | --help\n";

static int pick(const char *what, const char *v, int n, const char *(*name)(int)) {
    for (int i = 0; i < n; i++) if (str_eq(name(i), v)) return i;
    fprintf(stderr, "ctapj: unknown %s '%s'. Choose one of:", what, v);
    for (int i = 0; i < n; i++) fprintf(stderr, " %s", name(i));
    fputc('\n', stderr);
    exit(2);
}
static const char *kind_id(int i) { return KINDS[i].id; }
static const char *lang_id(int i) { return LANGS[i].id; }
static const char *db_id(int i)   { return DBS[i].id; }
static const char *cfg_id(int i)  { return CFG_IDS[i]; }

static const char *feature_id(int i) { return FEATURES[i].id; }
static const char *ability_id(int i) { return ABILITIES[i].id; }

/* "3.13" as the user knows it, or a position in the list as in earlier releases. */
static int pick_version(const char *what, const char *v, const Version *list, int n) {
    for (int i = 0; i < n; i++) if (str_eq(list[i].ver, v)) return i;
    if (v[0] >= '0' && v[0] < '0' + n && !v[1]) return v[0] - '0';
    fprintf(stderr, "ctapj: unknown %s '%s'. Choose one of:", what, v);
    for (int i = 0; i < n; i++) fprintf(stderr, " %s", list[i].ver);
    fputc('\n', stderr);
    exit(2);
}
/* "all", "none" or "a,b,c": fills one flag per name. */
static void pick_many(const char *what, const char *v, int n, const char *(*name)(int), bool *on) {
    for (int i = 0; i < n; i++) on[i] = str_eq(v, "all");
    if (str_eq(v, "all") || str_eq(v, "none") || !*v) return;
    for (size_t k; *v; v += k + (v[k] == ',')) { k = strcspn(v, ","); on[pick(what, tf("%.*s", (int)k, v), n, name)] = true; }
}

static void apply(Project *p, const char *arg) {
    const char *eq = strchr(arg, '=');
    if (!eq) { fprintf(stderr, "ctapj: expected key=value, got '%s'\n", arg); exit(2); }
    const char *k = tf("%.*s", (int)(eq - arg), arg), *v = eq + 1;
    if (str_eq(k, "kind")) project_set_kind(p, pick("kind", v, KIND_COUNT, kind_id));
    else if (str_eq(k, "lang")) { p->lang = pick("language", v, LANG_COUNT, lang_id); p->lang_ver = 0; }
    else if (str_eq(k, "ver")) p->lang_ver = pick_version(LANGS[p->lang].name, v, LANGS[p->lang].v, LANGS[p->lang].nv);
    else if (str_eq(k, "dbver")) p->db_ver = pick_version(DBS[p->db].name, v, DBS[p->db].v, DBS[p->db].nv);
    else if (str_eq(k, "db")) { p->db = pick("database", v, DB_COUNT, db_id); p->db_ver = p->db_port = 0; p->db_user[0] = 0; }
    else if (str_eq(k, "cfg")) p->cfg = pick("settings format", v, CFG_COUNT, cfg_id);
    else if (str_eq(k, "name")) STR_SET(p->name, v);
    else if (str_eq(k, "abilities")) {
        bool on[MAX_ABIL];
        pick_many("ability", v, NABILITIES, ability_id, on);
        for (int i = 0; i < NABILITIES; i++) {
            bool never = p->kind == KIND_WEB && ABILITIES[i].local;           /* files and network stay off public servers */
            if (on[i] && never && !str_eq(v, "all")) { fprintf(stderr, "ctapj: %s cannot run on a public website. Use kind=multi, gui, tui or cli.\n", ABILITIES[i].id); exit(2); }
            ability_set(p, i, on[i] && !never);
        }
    } else if (str_eq(k, "features")) {
        bool on[FEAT_COUNT];
        pick_many("feature", v, FEAT_COUNT, feature_id, on);
        if (p->kind != KIND_WEB && p->kind != KIND_MULTI) { fprintf(stderr, "ctapj: features are pages of a website. Put kind=web or kind=multi before them.\n"); exit(2); }
        for (int i = 0; i < FEAT_COUNT; i++) if (!on[i]) feature_set(p, i, false);
        for (int i = 0; i < FEAT_COUNT; i++) if (on[i]) feature_set(p, i, true);          /* last, because some bring others along */
    }
    else { fprintf(stderr, "ctapj: unknown key '%s'\n", k); exit(2); }
}
static int emit(Project *p, const char *out) {
    FileSet fs = {0};
    gen_build(p, &fs);
    bool ok;
    if (str_ends(out, ".zip")) { Buf z = {0}; gen_zip(p, &fs, &z); ok = file_write(out, z.p, z.n); buf_free(&z); }
    else ok = gen_write_dir(&fs, out) && project_save(p, tf("%s/%s.ctapj", out, to_slug(p->name)));      /* a folder can be opened and changed again, like a ZIP */
    if (ok) printf("%s: %d files\n", out, fs.n); else fprintf(stderr, "ctapj: cannot write %s\n", out);
    if (tmpl_problems) fprintf(stderr, "ctapj: %d template problems. Set CTAPJ_LINT=1 to list them.\n", tmpl_problems);
    gen_free(&fs); project_free(p);
    return ok && !tmpl_problems ? 0 : 1;
}
int run_cli(int argc, char **argv, bool *handled) {
    *handled = true;
    Project p = {0};
    const char *a = argc > 1 ? argv[1] : "";
    if (str_eq(a, "--help") || str_eq(a, "-h")) { fputs(USAGE, stdout); return 0; }
    if (str_eq(a, "--version") || str_eq(a, "-v")) { puts("CTapJ " CTAPJ_VERSION); return 0; }
    if (str_eq(a, "--list")) {
        for (int i = 0; i < NEXAMPLES; i++) printf("%2d  %-24s %-6s %-7s %s\n", i, EXAMPLES[i].name, KINDS[EXAMPLES[i].kind].id, LANGS[EXAMPLES[i].lang].id, EXAMPLES[i].blurb);
        puts("\nkind=");
        for (int i = 0; i < KIND_COUNT; i++) printf("    %-18s %s\n", KINDS[i].id, KINDS[i].name);
        puts("\nlang=                 ver=");
        for (int i = 0; i < LANG_COUNT; i++) { printf("    %-18s", LANGS[i].id); for (int k = 0; k < LANGS[i].nv; k++) printf(" %s", LANGS[i].v[k].ver); putchar('\n'); }
        puts("\ndb=                   dbver=");
        for (int i = 0; i < DB_COUNT; i++) { printf("    %-18s", DBS[i].id); for (int k = 0; k < DBS[i].nv && DBS[i].nv > 1; k++) printf(" %s", DBS[i].v[k].ver); putchar('\n'); }
        puts("\ncfg=");
        for (int i = 0; i < CFG_COUNT; i++) printf("    %-18s %s\n", CFG_IDS[i], CFG_FILES[i]);
        puts("\nfeatures=             (websites)");
        for (int i = 0; i < FEAT_COUNT; i++) printf("    %-18s %s\n", FEATURES[i].id, FEATURES[i].blurb);
        puts("\nabilities=            (* needs the computer it runs on, not for kind=web)");
        for (int i = 0; i < NABILITIES; i++) printf("    %-17s%c %s\n", ABILITIES[i].id, ABILITIES[i].local ? '*' : ' ', ABILITIES[i].blurb);
        return 0;
    }
    if (str_eq(a, "--example") && argc >= 4) {
        char *end;
        long n = strtol(argv[2], &end, 10);
        if (end == argv[2] || *end || n < 0 || n >= NEXAMPLES) { fprintf(stderr, "ctapj: examples are numbered 0 to %d\n", NEXAMPLES - 1); return 2; }
        fonts_scan();
        project_example(&p, (int)n);
        for (int i = 4; i < argc; i++) apply(&p, argv[i]);
        return emit(&p, argv[3]);
    }
    if (str_eq(a, "--generate") && argc == 4) {
        const char *err = "";
        fonts_scan();
        project_init(&p);
        if (!project_load(&p, argv[2], &err)) { fprintf(stderr, "ctapj: %s: %s\n", argv[2], err); return 1; }
        return emit(&p, argv[3]);
    }
    if (str_eq(a, "--icon") && argc == 3) {                       /* used by run.sh --install */
        Image im = ui_logo_image(256); Buf b = {0};
        png_encode(&b, &im);
        return file_write(argv[2], b.p, b.n) ? 0 : 1;
    }
    if (a[0] == '-') { fputs(USAGE, stderr); return 2; }
    *handled = false;
    return 0;
}
