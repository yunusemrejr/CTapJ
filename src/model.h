/* ============================================================================
 * model.h - the description of the app being made.
 *
 * A Project is plain data. The designer edits it, gen.c turns it into source
 * files, and project_save()/project_load() store it as JSON. Undo works on
 * serialised snapshots, so nothing here needs to know about undo.
 * ========================================================================== */
#ifndef CTAPJ_MODEL_H
#define CTAPJ_MODEL_H
#include "gfx.h"

typedef enum { KIND_WEB, KIND_GUI, KIND_MULTI, KIND_TUI, KIND_CLI, KIND_COUNT } AppKind;
typedef enum { LANG_PYTHON, LANG_JS, LANG_TS, LANG_GO, LANG_RUST, LANG_JAVA, LANG_PHP, LANG_C, LANG_CPP, LANG_COUNT } Lang;
typedef enum { DB_FILE, DB_SQLITE, DB_POSTGRES, DB_MYSQL, DB_MARIADB, DB_MSSQL, DB_COUNT } Db;
typedef enum { CFG_JSON, CFG_YAML, CFG_TOML, CFG_INI, CFG_ENV, CFG_COUNT } Cfg;
enum { TGT_LINUX_X64, TGT_LINUX_ARM64, TGT_MAC_X64, TGT_MAC_ARM64, TGT_WIN_X64, TGT_WIN_ARM64, TGT_COUNT };

typedef enum { FT_TEXT, FT_LONG, FT_NUMBER, FT_BOOL, FT_DATE, FT_EMAIL, FT_URL, FT_COUNT } FieldType;
typedef enum { ACC_PUBLIC, ACC_USER, ACC_OWNER, ACC_ADMIN, ACC_COUNT } Access;

typedef struct { char name[32]; int type; bool required; } Field;
/* A collection is one kind of record: a database table plus its API and forms. */
typedef struct {
    char name[32], label[48], parent[32];
    int  read, create, feature;                 /* feature: which recipe added it, -1 = the user */
    Field f[12]; int nf;
} Collection;

/* Everything the designer can place. The first group is stacked top to bottom on web
 * pages, the second is positioned freely in desktop windows, the last is a command. */
typedef enum {
    B_HERO, B_FEATURES, B_TEXT, B_IMAGE, B_STATS, B_PRICING, B_QUOTE, B_FAQ, B_CTA, B_LIST, B_FORM, B_AUTH, B_TOOL, B_HTML,
    B_HEADING, B_LABEL, B_INPUT, B_AREA, B_SELECT, B_CHECK, B_BUTTON, B_PICTURE, B_LINE, B_PANEL,
    B_COMMAND, B_COUNT
} BlockType;
#define IS_WEB_BLOCK(t)    ((t) <= B_HTML)
#define IS_WIDGET(t)       ((t) >= B_HEADING && (t) <= B_PANEL)

typedef struct {
    int  type, page, align, tone;               /* align 0 left 1 centre; tone 0 plain 1 tinted 2 brand */
    u32  id;                                    /* stable identity for selection and animation */
    float x, y, w, h; bool grow_w, grow_h;      /* desktop widgets only */
    char name[32];                              /* widget name = ability parameter it feeds; command name */
    char title[120], text[600], button[48], link[160];
    char items[900];                            /* one entry per line, parts separated by | */
    char bind[48];                              /* collection or ability this block works with */
} Block;
typedef struct { char title[48], slug[40]; bool nav; int feature; } Page;
typedef struct { char name[64]; Buf data; Image img; } Asset;
typedef struct { char *path, *text; size_t n; bool removed; } Override;

enum { OPT_DOCKER = 1, OPT_CI = 2, OPT_WEBFONTS = 4, OPT_LAUNCHER = 8 };
enum { MAX_PAGES = 48, MAX_COLL = 16, MAX_ABIL = 40 };

typedef struct {
    char name[64], tagline[160], about[400], author[64], email[80], version[16], app_id[80], website[120];
    int  license;
    int  kind, lang, lang_ver, db, db_ver, cfg, opts; u32 targets;
    int  port; char db_host[80], db_name[48], db_user[48]; int db_port;
    Color primary, accent, bg, fg; char font_head[48], font_body[48]; int radius;
    char logo[64];                              /* asset name, "" = generated from the initials */
    int  win_w, win_h;
    bool features[16], abil[MAX_ABIL];
    Page pages[MAX_PAGES]; int npages;
    Collection coll[MAX_COLL]; int ncoll;
    Block *blocks; int nblocks, cap;
    Asset *assets; int nassets;
    Override *over; int nover;
    u32  next_id;
} Project;

/* ---- lifetime ------------------------------------------------------------------- */
void project_init(Project *p);                   /* an empty but valid web project */
void project_free(Project *p);
void project_example(Project *p, int example);   /* index into EXAMPLES */
void project_set_kind(Project *p, int kind);     /* rebuilds the design for the new kind */
void project_fix(Project *p);                    /* repairs combinations that cannot exist */

/* ---- editing ---------------------------------------------------------------------- */
void feature_set(Project *p, int feature, bool on);
void ability_set(Project *p, int ability, bool on);
Block *block_add(Project *p, int type, int page, int at);     /* at: index within the page, -1 = end */
void block_remove(Project *p, u32 id);
Block *block_find(Project *p, u32 id);
int  block_index(const Project *p, u32 id);
int  page_blocks(const Project *p, int page, int *out, int max);
void block_move(Project *p, u32 id, int page, int at);        /* reorder within / between pages */
Block *block_duplicate(Project *p, u32 id);
int  page_add(Project *p, const char *title, int feature);
void page_readdress(Project *p, int page);       /* after a new title: gives the page a matching address and takes links along */
bool link_broken(const Project *p, const Block *b);           /* a button that leads to a page that does not exist */
const Block *broken_links(const Project *p, int *count);      /* the first such button, or NULL */
int  command_number(const Project *p);           /* the first n for which "command-n" is free */
void page_remove(Project *p, int page);
Collection *coll_find(Project *p, const char *name);
Collection *coll_add(Project *p, const char *label, int feature);
void coll_remove(Project *p, int i);
Asset *asset_find(Project *p, const char *name);
const char *asset_add(Project *p, const char *file, const char **err);  /* returns the stored name */
bool uses_auth(const Project *p);
bool uses_data(const Project *p);
const Override *override_find(const Project *p, const char *path);
void override_set(Project *p, const char *path, const char *text, size_t n, bool removed);
void override_clear(Project *p, const char *path);
void override_move(Project *p, const char *from, const char *to);     /* the edited file of a page whose address changed */

/* ---- storage --------------------------------------------------------------------------- */
void project_write(const Project *p, Buf *out, bool full);     /* full: with pictures and edited files */
bool project_read(Project *p, const char *json, size_t n, const char **err);
bool project_save(const Project *p, const char *path);
bool project_load(Project *p, const char *path, const char **err);
#endif
