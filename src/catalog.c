/* catalog.c - the tables behind every picker. Versions were checked in December 2026. */
#define _GNU_SOURCE
#include "catalog.h"
#include "icons.h"
#include "ui.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

const KindInfo KINDS[KIND_COUNT] = {
    [KIND_WEB]   = {"web",   "Web app",            IC_GLOBE,   "Pages, accounts, database and an API"},
    [KIND_GUI]   = {"gui",   "Desktop app",        IC_WINDOW,  "A native window with real controls"},
    [KIND_MULTI] = {"multi", "Multi-platform app", IC_DEVICES, "Desktop window and installable web app"},
    [KIND_TUI]   = {"tui",   "Terminal UI",        IC_TUI,     "Full screen, keyboard only, works over SSH"},
    [KIND_CLI]   = {"cli",   "Command line",       IC_TERM,    "Subcommands and flags, made for scripts"},
};
const LangInfo LANGS[LANG_COUNT] = {
    [LANG_PYTHON] = {"python", "Python", "py", "Only the standard library", {{"3.14","recommended"},{"3.15","latest"},{"3.13",""},{"3.12","security fixes"},{"3.11","security fixes"}}, 5, "Tkinter", "Python"},
    [LANG_JS]     = {"js", "JavaScript", "js", "Node.js, no framework needed", {{"24","LTS, recommended"},{"26","LTS, latest"},{"22","maintenance LTS"}}, 3, "Electron", "Node.js"},
    [LANG_TS]     = {"ts", "TypeScript", "ts", "Typed, runs directly on Node.js 24+", {{"7.1","latest"},{"7.0",""},{"6.0",""},{"5.9",""}}, 4, "Electron", "Node.js 24 or newer"},
    [LANG_GO]     = {"go", "Go", "go", "One static binary per platform", {{"1.27","latest"},{"1.26","supported"},{"1.25","end of life"},{"1.24","end of life"}}, 4, "Fyne", "Go"},
    [LANG_RUST]   = {"rust", "Rust", "rs", "Fast and memory-safe", {{"1.100","latest"},{"1.99",""},{"1.98",""},{"1.95",""},{"1.85","oldest supported"}}, 5, "egui", "Rust (cargo)"},
    [LANG_JAVA]   = {"java", "Java", "java", "Only the JDK, no build tool", {{"25","LTS, recommended"},{"27","latest"},{"21","LTS"},{"17","LTS"}}, 4, "Swing", "a JDK"},
    [LANG_PHP]    = {"php", "PHP", "php", "Runs on almost any web host", {{"8.5","recommended"},{"8.6","latest"},{"8.4",""},{"8.3","security fixes"},{"8.2","ends 31 Dec 2026"}}, 5, "Local web window", "PHP"},
    [LANG_C]      = {"c", "C", "c", "Smallest and fastest", {{"17","recommended"},{"23","latest"},{"11",""}}, 3, "GTK 4", "a C compiler and CMake"},
    [LANG_CPP]    = {"cpp", "C++", "cpp", "Native speed with a rich library", {{"20","recommended"},{"26","latest, needs GCC 14+"},{"23",""},{"17",""}}, 4, "Qt 6", "a C++ compiler and CMake"},
};
const DbInfo DBS[DB_COUNT] = {
    [DB_FILE]     = {"file",     "Built-in file store", "No server, for small sites", {{"1",""}}, 1, 0, ""},
    [DB_SQLITE]   = {"sqlite",   "SQLite",     "One file, real SQL", {{"3",""}}, 1, 0, ""},
    [DB_POSTGRES] = {"postgres", "PostgreSQL", "The all-rounder", {{"18",""},{"19","latest"},{"17",""},{"16",""},{"15",""}}, 5, 5432, "postgres"},
    [DB_MYSQL]    = {"mysql",    "MySQL",      "Common on shared hosting", {{"9.7","LTS"},{"26.10","latest"},{"8.4","LTS"}}, 3, 3306, "root"},
    [DB_MARIADB]  = {"mariadb",  "MariaDB",    "Open MySQL-compatible server", {{"12.3","LTS"},{"13.1","latest"},{"11.8","LTS"},{"11.4","LTS"},{"10.11","LTS"}}, 5, 3306, "root"},
    [DB_MSSQL]    = {"mssql",    "SQL Server", "For Microsoft environments", {{"2025","latest"},{"2022",""},{"2019",""}}, 3, 1433, "sa"},
};
/* Words each database keeps for itself. Generated SQL does not quote names, which keeps it
 * readable and identical everywhere, so gen.c renames fields that are listed here. Only words
 * that really fail are in the lists: renaming more would change the tables of existing apps. */
#define MYSQL_WORDS " accessible add all alter analyze and as asc asensitive before between bigint binary blob both by call cascade case change char character check collate column condition constraint continue convert create cross current_date current_time current_timestamp current_user cursor database databases day_hour day_minute day_second dec decimal declare default delayed delete desc describe deterministic distinct distinctrow div double drop dual each else elseif enclosed escaped except exists exit explain false fetch float for force foreign from fulltext grant group having high_priority hour_minute hour_second if ignore in index infile inner inout insensitive insert int integer intersect interval into is iterate join key keys kill leading leave left like limit linear lines load localtime localtimestamp lock long longblob longtext loop low_priority match maxvalue mediumblob mediumint mediumtext middleint minute_second mod modifies natural not null numeric on optimize option optionally or order out outer outfile over partition precision primary procedure purge range read read_write reads real recursive references regexp release rename repeat replace require resignal restrict return revoke right rlike row_number rows schema schemas select sensitive separator set show signal smallint spatial specific sql sqlexception sqlstate sqlwarning ssl starting straight_join table terminated then tinyblob tinyint tinytext to trailing trigger true undo union unique unlock unsigned update usage use using utc_date utc_time utc_timestamp values varbinary varchar varcharacter varying when where while window with write xor year_month zerofill "
static const char *const RESERVED[DB_COUNT] = {
    [DB_FILE] = "",
    [DB_SQLITE] = " add all alter and as autoincrement between case cast check collate commit constraint create current_date current_time current_timestamp default deferrable delete distinct drop else escape except exists foreign from group having in index insert intersect into is isnull join limit not nothing notnull null on or order primary raise references returning select set table then to transaction union unique update using values when where ",
    [DB_POSTGRES] = " all analyse analyze and any array as asc asymmetric authorization binary both case cast check collate collation column concurrently constraint create cross current_catalog current_date current_role current_schema current_time current_timestamp current_user default deferrable desc distinct do else end except false fetch for foreign freeze from full grant group having ilike in initially inner intersect into is isnull join lateral leading left like limit localtime localtimestamp natural not notnull null offset on only or order outer overlaps placing primary references returning right select session_user similar some symmetric system_user table tablesample then to trailing true union unique user using variadic verbose when where window with ",
    [DB_MYSQL] = MYSQL_WORDS "cube cume_dist dense_rank empty first_value function generated get grouping groups json_table lag last_value lateral lead manual nth_value ntile of parallel percent_rank qualify rank row stored system tablesample virtual ",
    [DB_MARIADB] = MYSQL_WORDS "current_role offset returning ",
    [DB_MSSQL] = " add all alter and any as asc authorization backup begin between break browse bulk by cascade case check checkpoint close clustered coalesce collate column commit compute constraint contains containstable continue convert create cross current current_date current_time current_timestamp current_user cursor database dbcc deallocate declare default delete deny desc disk distinct distributed double drop dump else end errlvl escape except exec execute exists exit external fetch file fillfactor for foreign freetext freetexttable from full function goto grant group having holdlock identity identity_insert identitycol if in index inner insert intersect into is join key kill left like lineno load merge national nocheck nonclustered not null nullif of off offsets on open opendatasource openquery openrowset openxml option or order outer over percent pivot plan precision primary print proc procedure public raiserror read readtext reconfigure references replication restore restrict return revert revoke right rollback rowcount rowguidcol rule save schema securityaudit select session_user set setuser shutdown some statistics system_user table tablesample textsize then to top tran transaction trigger truncate try_convert tsequal union unique unpivot update updatetext use user values varying view waitfor when where while with within writetext ",
};
bool db_reserved(int db, const char *word) { return strstr(RESERVED[db], tf(" %s ", word)) != NULL; }
const char *const CFG_IDS[CFG_COUNT]   = {"json", "yaml", "toml", "ini", "env"};
const char *const CFG_NAMES[CFG_COUNT] = {"JSON", "YAML", "TOML", "INI", ".env"};
const char *const CFG_FILES[CFG_COUNT] = {"config.json", "config.yaml", "config.toml", "config.ini", ".env"};
const char *const TARGET_IDS[TGT_COUNT]   = {"linux_x64", "linux_arm64", "mac_x64", "mac_arm64", "win_x64", "win_arm64"};
const char *const TARGET_NAMES[TGT_COUNT] = {"Linux x86-64", "Linux ARM64", "macOS Intel", "macOS Apple silicon", "Windows x86-64", "Windows ARM64"};
const char *const LICENSES[] = {"MIT", "Apache-2.0", "GPL-3.0-or-later", "BSD-3-Clause", "Proprietary"};
const int NLICENSES = COUNT(LICENSES);
const char *const FIELD_NAMES[FT_COUNT] = {"Short text", "Long text", "Number", "Yes / no", "Date", "Email", "Link"};
const char *const FIELD_IDS[FT_COUNT]   = {"text", "long", "number", "bool", "date", "email", "url"};
const char *const ACCESS_NAMES[ACC_COUNT] = {"Everyone", "Signed-in users", "Only the author", "Admins"};

const FeatureInfo FEATURES[FEAT_COUNT] = {
    [FEAT_ABOUT]    = {"about",    "About page",       IC_INFO,  "Who you are, with key figures"},
    [FEAT_SERVICES] = {"services", "Services",         IC_LIST,  "What you offer, pricing and questions"},
    [FEAT_CONTACT]  = {"contact",  "Contact form",     IC_FORM,  "Messages land in your database"},
    [FEAT_AUTH]     = {"auth",     "Login and signup", IC_LOCK,  "Accounts with hashed passwords"},
    [FEAT_BLOG]     = {"blog",     "Blog",             IC_FILE,  "Posts written by admins"},
    [FEAT_COMMENTS] = {"comments", "Comments",         IC_CHAT,  "Signed-in readers reply to posts"},
    [FEAT_FORUM]    = {"forum",    "Forum",            IC_CHAT,  "Threads and replies by members"},
    [FEAT_CATALOG]  = {"catalog",  "Product catalogue",IC_START, "Items with prices, plus enquiries"},
    [FEAT_TICKETS]  = {"tickets",  "Support tickets",  IC_HELP,  "Private requests per customer"},
    [FEAT_EVENTS]   = {"events",   "Events",           IC_CHECK, "Dates, places and registrations"},
    [FEAT_CONTACTS] = {"contacts", "Address book",     IC_USER,  "People, companies and notes"},
    [FEAT_ADMIN]    = {"admin",    "Admin panel",      IC_SLIDERS,"Manage every record in one place"},
};

#define TXT "text|Text|long|"
const AbilityInfo ABILITIES[] = {
    {"http_request", "HTTP request", "Network", IC_NET, "Call any REST API and read the reply", {"method|Method|choice:GET,POST,PUT,PATCH,DELETE,HEAD|GET", "url|URL|text|https://example.com", "headers|Headers|long|Accept: */*", "body|Body|long|"}, true},
    {"port_scan", "Port check", "Network", IC_NET, "See which TCP ports answer on a host", {"host|Host|text|127.0.0.1", "ports|Ports|text|22,80,443,8000-8010"}, true},
    {"dns_lookup", "DNS lookup", "Network", IC_GLOBE, "Find the addresses behind a name", {"host|Host|text|localhost"}, true},
    {"find_files", "Find files", "Files", IC_SEARCH, "Search a folder tree by name", {"dir|Folder|dir|.", "pattern|Name contains|text|"}, true},
    {"search_text", "Search in files", "Files", IC_SEARCH, "Find text inside many files", {"dir|Folder|dir|.", "query|Text to find|text|"}, true},
    {"bulk_rename", "Bulk rename", "Files", IC_SWAP, "Rename many files, with a preview", {"dir|Folder|dir|.", "find|Find|text|", "replace|Replace with|text|", "apply|Apply changes|yesno|no"}, true},
    {"replace_in_files", "Replace in files", "Files", IC_SWAP, "Change text across a folder, with a preview", {"dir|Folder|dir|.", "find|Find|text|", "replace|Replace with|text|", "apply|Apply changes|yesno|no"}, true},
    {"hash_file", "File checksum", "Files", IC_HASH, "SHA-256 of any file", {"path|File|file|"}, true},
    {"disk_usage", "Disk usage", "Files", IC_CHART, "What takes the space in a folder", {"dir|Folder|dir|."}, true},
    {"json_format", "Format JSON", "Documents", IC_CODE, "Validate and indent JSON", {TXT}, false},
    {"markdown_to_html", "Markdown to HTML", "Documents", IC_FILE, "Turn Markdown into clean HTML", {TXT}, false},
    {"text_stats", "Text statistics", "Documents", IC_CHART, "Lines, words, characters, reading time", {TXT}, false},
    {"sort_lines", "Sort lines", "Documents", IC_LIST, "Sort and optionally remove duplicates", {TXT, "unique|Remove duplicates|yesno|no"}, false},
    {"json_to_yaml", "JSON to YAML", "Converters", IC_SWAP, "Convert configuration files", {TXT}, false},
    {"csv_to_json", "CSV to JSON", "Converters", IC_SWAP, "Header row becomes property names", {TXT}, false},
    {"json_to_csv", "JSON to CSV", "Converters", IC_SWAP, "Array of objects becomes a table", {TXT}, false},
    {"base64_encode", "Base64 encode", "Converters", IC_SWAP, "Text to Base64", {TXT}, false},
    {"base64_decode", "Base64 decode", "Converters", IC_SWAP, "Base64 back to text", {TXT}, false},
    {"url_encode", "URL encode", "Converters", IC_SWAP, "Make text safe for links", {TXT}, false},
    {"hash_text", "SHA-256 of text", "Converters", IC_HASH, "Fingerprint a piece of text", {TXT}, false},
    {"timestamp", "Timestamps", "Converters", IC_REFRESH, "Unix time to date and back", {"value|Unix seconds or YYYY-MM-DD HH:MM:SS|text|0"}, false},
    {"csv_stats", "Column statistics", "Data", IC_CHART, "Count, min, max and mean per column", {TXT}, false},
    {"csv_filter", "Filter rows", "Data", IC_LIST, "Keep rows where a column contains text", {TXT, "column|Column|text|", "contains|Contains|text|"}, false},
    {"csv_sort", "Sort rows", "Data", IC_LIST, "Order a table by one column", {TXT, "column|Column|text|", "order|Order|choice:asc,desc|asc"}, false},
    {"system_info", "System information", "System", IC_CPU, "OS, processor and runtime", {NULL}, true},
    {"note_add", "Add a note", "Records", IC_PLUS, "Save a line of text", {"text|Note|text|"}, true},
    {"note_list", "List notes", "Records", IC_LIST, "Show saved notes", {NULL}, true},
    {"note_remove", "Remove a note", "Records", IC_TRASH, "Delete by number", {"number|Number|text|1"}, true},
};
const int NABILITIES = COUNT(ABILITIES);
int ability_index(const char *id) { for (int i = 0; i < NABILITIES; i++) if (str_eq(ABILITIES[i].id, id)) return i; return -1; }

const Palette PALETTES[] = {
    {"Harbour", 0x0E5E6F, 0xF2A541, 0xFFFFFF, 0x12262B}, {"Terminal green", 0x3DDC84, 0xE8F0EA, 0x0C1410, 0xDCE8E0}, {"Brick", 0xA63D2F, 0x2F6690, 0xFBF7F4, 0x2A1B17},
    {"Orchard", 0x3B7A3E, 0xE07A2F, 0xFAFCF7, 0x1C2A1B}, {"Ink", 0x1F2A44, 0xD9A441, 0xFFFFFF, 0x161C2B}, {"Violet hour", 0x5B3E96, 0xF26B5B, 0xFCFAFF, 0x231A38},
    {"Cobalt", 0x1F4FD8, 0xFFB000, 0xFFFFFF, 0x10192E}, {"Night shift", 0x7CB7FF, 0xFFD166, 0x10151F, 0xE4EAF3}, {"Rose", 0xB8325E, 0x2B6777, 0xFFF9FA, 0x2E1720},
    {"Olive", 0x6B7A2A, 0xB5502B, 0xFBFBF3, 0x24270F}, {"Graphite", 0x2E3338, 0x00A389, 0xF7F8F8, 0x1B1E21}, {"Amber screen", 0xFFB000, 0xFF7A3D, 0x17120A, 0xF3E3C4},
    {"Lagoon", 0x00827F, 0xE4576B, 0xF6FCFB, 0x0B2A2A}, {"Plum", 0x6D214F, 0xC9973B, 0xFFFBFD, 0x2A0F1F}, {"Sky", 0x0277BD, 0xF57C00, 0xFFFFFF, 0x102A3A},
    {"Moss at night", 0x9CCC65, 0xFFCA6B, 0x11180F, 0xE3EBDD}, {"Newsprint", 0x222222, 0xC8102E, 0xFAF9F5, 0x1A1A1A}, {"Clinic", 0x1976A3, 0x53B175, 0xFFFFFF, 0x1C2B33},
};
const int NPALETTES = COUNT(PALETTES);

const NamedColor COLORS[] = {
    {"aliceblue",0xF0F8FF},{"antiquewhite",0xFAEBD7},{"aqua",0x00FFFF},{"aquamarine",0x7FFFD4},{"azure",0xF0FFFF},{"beige",0xF5F5DC},{"bisque",0xFFE4C4},{"black",0},{"blanchedalmond",0xFFEBCD},{"blue",0x0000FF},{"blueviolet",0x8A2BE2},{"brown",0xA52A2A},{"burlywood",0xDEB887},{"cadetblue",0x5F9EA0},{"chartreuse",0x7FFF00},{"chocolate",0xD2691E},{"coral",0xFF7F50},{"cornflowerblue",0x6495ED},{"cornsilk",0xFFF8DC},{"crimson",0xDC143C},{"cyan",0x00FFFF},{"darkblue",0x00008B},{"darkcyan",0x008B8B},{"darkgoldenrod",0xB8860B},{"darkgray",0xA9A9A9},{"darkgreen",0x006400},{"darkkhaki",0xBDB76B},{"darkmagenta",0x8B008B},{"darkolivegreen",0x556B2F},{"darkorange",0xFF8C00},{"darkorchid",0x9932CC},{"darkred",0x8B0000},{"darksalmon",0xE9967A},{"darkseagreen",0x8FBC8F},{"darkslateblue",0x483D8B},{"darkslategray",0x2F4F4F},{"darkturquoise",0x00CED1},{"darkviolet",0x9400D3},{"deeppink",0xFF1493},{"deepskyblue",0x00BFFF},{"dimgray",0x696969},{"dodgerblue",0x1E90FF},{"firebrick",0xB22222},{"floralwhite",0xFFFAF0},{"forestgreen",0x228B22},{"fuchsia",0xFF00FF},{"gainsboro",0xDCDCDC},{"ghostwhite",0xF8F8FF},{"gold",0xFFD700},{"goldenrod",0xDAA520},{"gray",0x808080},{"green",0x008000},{"greenyellow",0xADFF2F},{"honeydew",0xF0FFF0},{"hotpink",0xFF69B4},{"indianred",0xCD5C5C},{"indigo",0x4B0082},{"ivory",0xFFFFF0},{"khaki",0xF0E68C},{"lavender",0xE6E6FA},{"lavenderblush",0xFFF0F5},{"lawngreen",0x7CFC00},{"lemonchiffon",0xFFFACD},{"lightblue",0xADD8E6},{"lightcoral",0xF08080},{"lightcyan",0xE0FFFF},{"lightgray",0xD3D3D3},{"lightgreen",0x90EE90},{"lightpink",0xFFB6C1},{"lightsalmon",0xFFA07A},{"lightseagreen",0x20B2AA},{"lightskyblue",0x87CEFA},{"lightslategray",0x778899},{"lightsteelblue",0xB0C4DE},{"lightyellow",0xFFFFE0},{"lime",0x00FF00},{"limegreen",0x32CD32},{"linen",0xFAF0E6},{"magenta",0xFF00FF},{"maroon",0x800000},{"mediumaquamarine",0x66CDAA},{"mediumblue",0x0000CD},{"mediumorchid",0xBA55D3},{"mediumpurple",0x9370DB},{"mediumseagreen",0x3CB371},{"mediumslateblue",0x7B68EE},{"mediumspringgreen",0x00FA9A},{"mediumturquoise",0x48D1CC},{"mediumvioletred",0xC71585},{"midnightblue",0x191970},{"mintcream",0xF5FFFA},{"mistyrose",0xFFE4E1},{"moccasin",0xFFE4B5},{"navajowhite",0xFFDEAD},{"navy",0x000080},{"oldlace",0xFDF5E6},{"olive",0x808000},{"olivedrab",0x6B8E23},{"orange",0xFFA500},{"orangered",0xFF4500},{"orchid",0xDA70D6},{"palegoldenrod",0xEEE8AA},{"palegreen",0x98FB98},{"paleturquoise",0xAFEEEE},{"palevioletred",0xDB7093},{"papayawhip",0xFFEFD5},{"peachpuff",0xFFDAB9},{"peru",0xCD853F},{"pink",0xFFC0CB},{"plum",0xDDA0DD},{"powderblue",0xB0E0E6},{"purple",0x800080},{"rebeccapurple",0x663399},{"red",0xFF0000},{"rosybrown",0xBC8F8F},{"royalblue",0x4169E1},{"saddlebrown",0x8B4513},{"salmon",0xFA8072},{"sandybrown",0xF4A460},{"seagreen",0x2E8B57},{"seashell",0xFFF5EE},{"sienna",0xA0522D},{"silver",0xC0C0C0},{"skyblue",0x87CEEB},{"slateblue",0x6A5ACD},{"slategray",0x708090},{"snow",0xFFFAFA},{"springgreen",0x00FF7F},{"steelblue",0x4682B4},{"tan",0xD2B48C},{"teal",0x008080},{"thistle",0xD8BFD8},{"tomato",0xFF6347},{"turquoise",0x40E0D0},{"violet",0xEE82EE},{"wheat",0xF5DEB3},{"white",0xFFFFFF},{"whitesmoke",0xF5F5F5},{"yellow",0xFFFF00},{"yellowgreen",0x9ACD32},
};
const int NCOLORS = COUNT(COLORS);
Color named_color(const char *name, bool *ok) {
    for (int i = 0; i < NCOLORS; i++) if (str_ieq(COLORS[i].name, name)) { *ok = true; return RGB(COLORS[i].rgb); }
    *ok = false;
    return 0;
}

/* ---- fonts: a catalogue of open web fonts merged with what is installed ----------------------- */
FontEntry *FONTS;
int NFONTS;
static const char *const WEB_FONTS[5] = {
    [FC_SANS]    = "Inter|Roboto|Open Sans|Lato|Source Sans 3|Noto Sans|Fira Sans|IBM Plex Sans|Work Sans|Nunito Sans|PT Sans|Ubuntu|Cabin|Karla|Mukta|Barlow|Hind|Libre Franklin|Public Sans|Asap|Oxygen|Assistant|Heebo|Archivo|Atkinson Hyperlegible|Albert Sans|Instrument Sans|Onest|Hanken Grotesk|Schibsted Grotesk|Overpass|Red Hat Text|Catamaran|Signika|Titillium Web|Exo 2|Encode Sans|Commissioner|Golos Text|Figtree",
    [FC_SERIF]   = "Merriweather|Lora|Playfair Display|PT Serif|Noto Serif|Source Serif 4|Crimson Text|Libre Baskerville|EB Garamond|Bitter|Cormorant Garamond|IBM Plex Serif|Spectral|Newsreader|Literata|Vollkorn|Cardo|Domine|Alegreya|Zilla Slab|Roboto Slab|Arvo|Gelasio|Fraunces|DM Serif Display|Instrument Serif|Frank Ruhl Libre|Old Standard TT|Petrona|Brygada 1918",
    [FC_GEO]     = "Montserrat|Poppins|Raleway|DM Sans|Nunito|Quicksand|Josefin Sans|Rubik|Manrope|Outfit|Urbanist|Plus Jakarta Sans|Space Grotesk|Sora|Lexend|Red Hat Display|Jost|Varela Round|Comfortaa|Kanit|Prompt|Mulish|Questrial|Didact Gothic|Be Vietnam Pro|Epilogue|Syne|Unbounded|Readex Pro|Gantari",
    [FC_MONO]    = "JetBrains Mono|Fira Code|Source Code Pro|IBM Plex Mono|Roboto Mono|Space Mono|Inconsolata|Ubuntu Mono|Anonymous Pro|DM Mono|Red Hat Mono|Overpass Mono|Noto Sans Mono|Courier Prime|Martian Mono|Geist Mono",
    [FC_DISPLAY] = "Oswald|Bebas Neue|Anton|Archivo Black|Abril Fatface|Righteous|Alfa Slab One|Teko|Fjalla One|Passion One|Lobster|Pacifico|Bungee|Staatliches|Saira Condensed|Barlow Condensed|Big Shoulders Display|Chivo|Ultra|Paytone One",
};
static FontEntry *font_slot(const char *name, FontClass cls, bool web) {
    static int cap;
    for (int i = 0; i < NFONTS; i++) if (str_ieq(FONTS[i].name, name)) return &FONTS[i];
    if (NFONTS == cap) { cap = cap ? cap * 2 : 256; FONTS = xrealloc(FONTS, (size_t)cap * sizeof *FONTS); }
    FontEntry *f = &FONTS[NFONTS++];
    *f = (FontEntry){.cls = cls, .web = web};
    STR_SET(f->name, name);
    return f;
}
static FontClass guess_class(const char *n) {
    if (strcasestr(n, "mono") || strcasestr(n, "code") || strcasestr(n, "courier") || strcasestr(n, "consol")) return FC_MONO;
    if (strcasestr(n, "sans")) return FC_SANS;
    if (strcasestr(n, "serif") || strcasestr(n, "roman") || strcasestr(n, "times") || strcasestr(n, "garamond") || strcasestr(n, "slab") || strcasestr(n, "book")) return FC_SERIF;
    return FC_SANS;
}
static void scan_dir(const char *dir, int depth) {
    DIR *d = depth < 7 ? opendir(dir) : NULL;
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.') continue;
        char path[2048];
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
        if (e->d_type == DT_DIR || (e->d_type != DT_REG && dir_exists(path))) { scan_dir(path, depth + 1); continue; }
        const char *x = path_ext(path);
        if (!str_ieq(x, "ttf") && !str_ieq(x, "ttc") && !str_ieq(x, "otf")) continue;
        char fam[64]; int w; bool it;
        int fd = open(path, O_RDONLY | O_CLOEXEC);           /* mapped, so only the few pages with names are read */
        struct stat st;
        void *m = fd >= 0 && fstat(fd, &st) == 0 && st.st_size > 64 ? mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
        if (fd >= 0) close(fd);
        if (m == MAP_FAILED) continue;
        if (NFONTS < 900 && font_names(m, (size_t)st.st_size, 0, fam, &w, &it) && !it && fam[0] != '.') {
            FontEntry *f = font_slot(fam, guess_class(fam), false);
            bool usable = !str_ieq(x, "otf");                /* PostScript outlines are listed but previewed with a stand-in */
            if (usable && w >= 350 && w <= 500 && !f->file) f->file = xstrdup(path);
            if (usable && w >= 600 && w <= 800 && !f->bold) f->bold = xstrdup(path);
        }
        munmap(m, (size_t)st.st_size);
    }
    closedir(d);
}
static int font_cmp(const void *a, const void *b) { return strcasecmp(((const FontEntry *)a)->name, ((const FontEntry *)b)->name); }
void fonts_scan(void) {
    for (int c = 0; c < 5; c++) for (int i = 0; *part(WEB_FONTS[c], i); i++) font_slot(part(WEB_FONTS[c], i), (FontClass)c, true);
    scan_dir("/usr/share/fonts", 0); scan_dir("/usr/local/share/fonts", 0);
    scan_dir(tf("%s/.fonts", home_dir()), 0); scan_dir(tf("%s/.local/share/fonts", home_dir()), 0);
    qsort(FONTS, (size_t)NFONTS, sizeof *FONTS, font_cmp);
}
int font_index(const char *name) { for (int i = 0; i < NFONTS; i++) if (str_ieq(FONTS[i].name, name)) return i; return -1; }
static Font *open_font(const char *path) {
    Buf b = {0};
    if (!path || !file_read(path, &b)) return NULL;
    Font *f = font_from_memory((u8 *)b.p, b.n, true);
    if (!f) return NULL;
    if (!font_has(f, 'a') || !font_has(f, 'Z')) { font_free(f); return NULL; }     /* symbol fonts cannot show a preview */
    return f;
}
Font *font_for(const char *name, bool bold) {
    int i = font_index(name);
    FontClass c = i >= 0 ? FONTS[i].cls : guess_class(name);
    if (i >= 0) {
        FontEntry *f = &FONTS[i];
        if (!f->tried) { f->tried = true; f->loaded = open_font(f->file); f->loaded_bold = open_font(f->bold); }
        if (bold && f->loaded_bold) return f->loaded_bold;
        if (f->loaded) return f->loaded;
        if (f->loaded_bold) return f->loaded_bold;
    }
    switch (c) {
    case FC_SERIF: return bold ? F_SERIFB : F_SERIF;
    case FC_GEO:   return bold ? F_GEOB : F_GEO;
    case FC_MONO:  return bold ? F_CODEB : F_CODE;
    case FC_DISPLAY: return F_BOLD;
    default:       return bold ? F_SEMI : F_UI;
    }
}

/* ---- starting points ------------------------------------------------------------------------------ */
const Example EXAMPLES[] = {
    {"Company website", "Pages, services, news and a contact form", "Reliable work, delivered on time", KIND_WEB, LANG_PHP, DB_SQLITE, 0, "Montserrat", "Open Sans", "about services contact auth blog admin", ""},
    {"Community forum", "Members, threads, replies and moderation", "Ask, answer, get better together", KIND_WEB, LANG_GO, DB_POSTGRES, 5, "DM Sans", "DM Sans", "auth forum admin", ""},
    {"Blog with comments", "Posts, reader accounts and discussion", "Notes on building useful things", KIND_WEB, LANG_JS, DB_SQLITE, 16, "Lora", "Source Sans 3", "about auth blog comments admin", ""},
    {"Product catalogue", "Items, prices and enquiries", "Good tools for careful people", KIND_WEB, LANG_PYTHON, DB_POSTGRES, 3, "Bitter", "Fira Sans", "about catalog contact auth admin", ""},
    {"Support desk", "Private tickets with replies", "We answer every request", KIND_WEB, LANG_JAVA, DB_MYSQL, 17, "Roboto", "Roboto", "auth tickets contact admin", ""},
    {"Events and signups", "Programme, places and registrations", "Come for the talks, stay for the people", KIND_WEB, LANG_TS, DB_MARIADB, 8, "Poppins", "Open Sans", "about events contact auth admin", ""},
    {"REST client", "Send requests, inspect replies", "Talk to any API", KIND_GUI, LANG_JAVA, DB_FILE, 10, "Inter", "Inter", "", "http_request json_format base64_encode url_encode"},
    {"Protocol converter", "JSON, YAML, CSV, Base64 and URLs", "One format in, another one out", KIND_GUI, LANG_C, DB_FILE, 12, "Inter", "Inter", "", "json_to_yaml csv_to_json json_to_csv base64_encode base64_decode url_encode timestamp"},
    {"DataOps workbench", "Clean, filter, sort and summarise tables", "Know your data before you ship it", KIND_GUI, LANG_PYTHON, DB_FILE, 14, "Source Sans 3", "Source Sans 3", "", "csv_stats csv_filter csv_sort csv_to_json json_to_csv"},
    {"File toolbox", "Find, rename and replace in bulk", "Many files, one careful move", KIND_GUI, LANG_CPP, DB_FILE, 2, "Fira Sans", "Fira Sans", "", "find_files search_text bulk_rename replace_in_files hash_file disk_usage"},
    {"Address book", "People and notes, on desktop and phone", "Remember everyone", KIND_MULTI, LANG_PYTHON, DB_SQLITE, 6, "Nunito", "Nunito", "contacts", ""},
    {"Everyday toolbox", "Converters and checks in one window", "Small jobs, done here", KIND_MULTI, LANG_GO, DB_FILE, 7, "Space Grotesk", "Inter", "", "json_format csv_to_json markdown_to_html hash_text timestamp text_stats"},
    {"Network toolkit", "Ports, DNS and HTTP in the terminal", "See what the network sees", KIND_TUI, LANG_GO, DB_FILE, 1, "JetBrains Mono", "JetBrains Mono", "", "port_scan dns_lookup http_request system_info"},
    {"File commander", "Search, rename and measure folders", "Tidy folders without leaving the shell", KIND_TUI, LANG_RUST, DB_FILE, 11, "JetBrains Mono", "JetBrains Mono", "", "find_files search_text bulk_rename replace_in_files disk_usage hash_file"},
    {"Document desk", "Format, convert and count text", "Clean documents, every time", KIND_TUI, LANG_PYTHON, DB_FILE, 7, "Fira Code", "Fira Code", "", "json_format markdown_to_html text_stats sort_lines json_to_yaml"},
    {"Notes in the terminal", "Capture and list quick notes", "Write it down, move on", KIND_CLI, LANG_C, DB_FILE, 15, "JetBrains Mono", "JetBrains Mono", "", "note_add note_list note_remove"},
    {"Data pipeline tool", "Scriptable CSV and JSON steps", "Pipe it, shape it, ship it", KIND_CLI, LANG_RUST, DB_FILE, 4, "JetBrains Mono", "JetBrains Mono", "", "csv_to_json json_to_csv csv_stats csv_filter csv_sort json_format"},
    {"Developer pocket knife", "Everyday helpers for scripts", "The small tools you keep looking for", KIND_CLI, LANG_JS, DB_FILE, 6, "JetBrains Mono", "JetBrains Mono", "", "base64_encode base64_decode url_encode hash_text timestamp json_format system_info"},
};
const int NEXAMPLES = COUNT(EXAMPLES);

const BlockInfo BLOCKS[B_COUNT] = {
    [B_HERO] = {"Hero", IC_HERO}, [B_FEATURES] = {"Feature grid", IC_COLUMNS}, [B_TEXT] = {"Text", IC_TYPE}, [B_IMAGE] = {"Picture", IC_IMAGE}, [B_STATS] = {"Key figures", IC_CHART},
    [B_PRICING] = {"Pricing", IC_LIST}, [B_QUOTE] = {"Quote", IC_CHAT}, [B_FAQ] = {"Questions", IC_HELP}, [B_CTA] = {"Call to action", IC_BOLT}, [B_LIST] = {"Record list", IC_DB},
    [B_FORM] = {"Record form", IC_FORM}, [B_AUTH] = {"Login / signup", IC_LOCK}, [B_TOOL] = {"Tool", IC_BOLT}, [B_HTML] = {"Custom HTML", IC_CODE},
    [B_HEADING] = {"Heading", IC_TYPE}, [B_LABEL] = {"Label", IC_TYPE}, [B_INPUT] = {"Text field", IC_FORM}, [B_AREA] = {"Text area", IC_ALIGN_L}, [B_SELECT] = {"Dropdown", IC_CHEV_D},
    [B_CHECK] = {"Checkbox", IC_CHECK}, [B_BUTTON] = {"Button", IC_BOLT}, [B_PICTURE] = {"Logo", IC_IMAGE}, [B_LINE] = {"Divider", IC_MINUS}, [B_PANEL] = {"Panel", IC_WINDOW}, [B_COMMAND] = {"Command", IC_TERM},
};
