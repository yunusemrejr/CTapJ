/* ============================================================================
 * catalog.h - everything the user can choose from, as constant tables.
 *
 * To add a language version, a palette, a font or an ability name, edit the
 * tables in catalog.c. New abilities also need an implementation in the core
 * template of each language (see docs/TEMPLATES.md).
 * ========================================================================== */
#ifndef CTAPJ_CATALOG_H
#define CTAPJ_CATALOG_H
#include "model.h"

typedef struct { const char *id, *name, *icon, *blurb; } KindInfo;
extern const KindInfo KINDS[KIND_COUNT];

typedef struct { const char *ver, *note; } Version;            /* ver is what templates see */
typedef struct {
    const char *id, *name, *ext, *blurb;
    Version v[6]; int nv;
    const char *gui;                                           /* native toolkit used for desktop apps */
    const char *needs;                                         /* what the user must have installed */
} LangInfo;
extern const LangInfo LANGS[LANG_COUNT];

typedef struct { const char *id, *name, *blurb; Version v[5]; int nv, port; const char *user; } DbInfo;
extern const DbInfo DBS[DB_COUNT];
bool db_reserved(int db, const char *word);                    /* true when word cannot be the name of a column */
extern const char *const CFG_IDS[CFG_COUNT], *const CFG_NAMES[CFG_COUNT], *const CFG_FILES[CFG_COUNT];
extern const char *const TARGET_IDS[TGT_COUNT], *const TARGET_NAMES[TGT_COUNT];
extern const char *const LICENSES[], *const FIELD_NAMES[FT_COUNT], *const FIELD_IDS[FT_COUNT], *const ACCESS_NAMES[ACC_COUNT];
extern const int NLICENSES;

/* Web features: each adds pages, collections and blocks in one click. */
enum { FEAT_ABOUT, FEAT_SERVICES, FEAT_CONTACT, FEAT_AUTH, FEAT_BLOG, FEAT_COMMENTS, FEAT_FORUM, FEAT_CATALOG, FEAT_TICKETS, FEAT_EVENTS, FEAT_CONTACTS, FEAT_ADMIN, FEAT_COUNT };
typedef struct { const char *id, *name, *icon, *blurb; } FeatureInfo;
extern const FeatureInfo FEATURES[FEAT_COUNT];

/* Abilities: functions the generated app can perform. A parameter is "name|label|type|default"
 * with type one of text, long, file, dir, yesno or choice:a,b,c. */
typedef struct {
    const char *id, *name, *group, *icon, *blurb;
    const char *params[5];
    bool local;                                                /* touches files or network: never on public servers */
} AbilityInfo;
extern const AbilityInfo ABILITIES[];
extern const int NABILITIES;
int ability_index(const char *id);

typedef struct { const char *name; u32 primary, accent, bg, fg; } Palette;
extern const Palette PALETTES[];
extern const int NPALETTES;
typedef struct { const char *name; u32 rgb; } NamedColor;
extern const NamedColor COLORS[];
extern const int NCOLORS;
Color named_color(const char *name, bool *ok);

typedef enum { FC_SANS, FC_SERIF, FC_GEO, FC_MONO, FC_DISPLAY } FontClass;
typedef struct { char name[48]; FontClass cls; bool web; char *file, *bold; Font *loaded, *loaded_bold; bool tried; } FontEntry;
extern FontEntry *FONTS;                                       /* catalogue plus everything installed, sorted */
extern int NFONTS;
void fonts_scan(void);
int  font_index(const char *name);
Font *font_for(const char *name, bool bold);                   /* the real font when installed, else the closest built-in */

typedef struct { const char *name, *blurb, *tagline; int kind, lang, db, palette; const char *head, *body; const char *features, *abilities; } Example;
extern const Example EXAMPLES[];
extern const int NEXAMPLES;

typedef struct { const char *name, *icon; } BlockInfo;
extern const BlockInfo BLOCKS[B_COUNT];
#endif
