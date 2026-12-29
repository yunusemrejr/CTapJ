/* model.c - building, editing and storing projects. */
#define _GNU_SOURCE
#include "catalog.h"
#include "codec.h"
#include "json.h"
#include <stdio.h>
#include <stdlib.h>

/* ---- blocks ------------------------------------------------------------------------ */
Block *block_find(Project *p, u32 id) { for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].id == id) return &p->blocks[i]; return NULL; }
int block_index(const Project *p, u32 id) { for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].id == id) return i; return -1; }
int page_blocks(const Project *p, int page, int *out, int max) {
    int n = 0;
    for (int i = 0; i < p->nblocks && n < max; i++) if (p->blocks[i].page == page) out[n++] = i;
    return n;
}
/* Array position that puts a block at index `at` of `page`; the array order is the page order. */
static int slot_for(const Project *p, int page, int at) {
    int seen = 0, last = p->nblocks;
    for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].page == page) { if (seen++ == at) return i; last = i + 1; }
    return last;
}
Block *block_add(Project *p, int type, int page, int at) {
    static const struct { const char *title, *text, *button, *link, *items; float w, h; } def[B_COUNT] = {
        [B_HERO] = {"Say what you do in one line", "Add one sentence that tells visitors why it matters to them.", "Get started", "#", "", 0, 0},
        [B_FEATURES] = {"What you get", "", "", "", "First benefit|Describe the result, not the mechanism.\nSecond benefit|Keep each point to one idea.\nThird benefit|Three is usually enough.", 0, 0},
        [B_TEXT] = {"A section title", "Write a short paragraph here. Double-click to edit it, or use the panel on the right for longer text.", "", "", "", 0, 0},
        [B_IMAGE] = {"", "Describe the picture for people who cannot see it", "", "", "", 0, 0},
        [B_STATS] = {"", "", "", "", "3|Replace with a real figure\n12|Another figure you can prove\n24 h|Something people care about", 0, 0},
        [B_PRICING] = {"Simple pricing", "", "Choose", "#", "Starter|$0|For trying things out\nTeam|$19|For growing groups\nCompany|$79|For whole organisations", 0, 0},
        [B_QUOTE] = {"Name, role", "Put a sentence from a real customer here.", "", "", "", 0, 0},
        [B_FAQ] = {"Common questions", "", "", "", "How do I start?|Create an account, then follow the first steps on screen.\nCan I leave at any time?|Yes. Your data stays yours.", 0, 0},
        [B_CTA] = {"Ready when you are", "Tell people what happens after they click.", "Contact us", "#", "", 0, 0},
        [B_LIST] = {"Records", "", "", "", "", 0, 0}, [B_FORM] = {"New record", "", "Save", "", "", 0, 0},
        [B_AUTH] = {"Welcome back", "", "Log in", "", "", 0, 0}, [B_TOOL] = {"", "", "Run", "", "", 0, 0},
        [B_HTML] = {"Custom HTML", "<div class=\"note\">Your own markup goes here.</div>", "", "", "", 0, 0},
        [B_HEADING] = {"Heading", "", "", "", "", 260, 34}, [B_LABEL] = {"Label", "", "", "", "", 200, 22}, [B_INPUT] = {"", "Type here", "", "", "", 240, 34},
        [B_AREA] = {"", "", "", "", "", 320, 140}, [B_SELECT] = {"", "", "", "", "First\nSecond\nThird", 180, 34}, [B_CHECK] = {"Option", "", "", "", "", 180, 26},
        [B_BUTTON] = {"Button", "", "", "", "", 130, 36}, [B_PICTURE] = {"", "", "", "", "", 72, 72}, [B_LINE] = {"", "", "", "", "", 300, 2}, [B_PANEL] = {"", "", "", "", "", 300, 160},
        [B_COMMAND] = {"New command", "Explain what this command does", "", "Hello {name}", "name|Name|text|world", 0, 0},
    };
    if (p->nblocks == p->cap) { p->cap = p->cap ? p->cap * 2 : 64; p->blocks = xrealloc(p->blocks, (size_t)p->cap * sizeof *p->blocks); }
    int i = at < 0 ? slot_for(p, page, 1 << 20) : slot_for(p, page, at);
    memmove(p->blocks + i + 1, p->blocks + i, (size_t)(p->nblocks - i) * sizeof *p->blocks);
    p->nblocks++;
    Block *b = &p->blocks[i];
    *b = (Block){.type = type, .page = page, .id = ++p->next_id, .x = 28, .y = 28, .w = def[type].w, .h = def[type].h};
    if (def[type].title) { STR_SET(b->title, def[type].title); STR_SET(b->text, def[type].text); STR_SET(b->button, def[type].button); STR_SET(b->link, def[type].link); STR_SET(b->items, def[type].items); }
    if (type == B_COMMAND) STR_SET(b->bind, "custom");
    if (type == B_CTA) b->tone = 2;
    if (type == B_HERO || type == B_CTA || type == B_STATS || type == B_QUOTE) b->align = 1;
    if ((type == B_LIST || type == B_FORM) && p->ncoll) STR_SET(b->bind, p->coll[0].name);
    return b;
}
void block_remove(Project *p, u32 id) {
    int i = block_index(p, id);
    if (i < 0) return;
    memmove(p->blocks + i, p->blocks + i + 1, (size_t)(p->nblocks - i - 1) * sizeof *p->blocks);
    p->nblocks--;
}
void block_move(Project *p, u32 id, int page, int at) {
    int i = block_index(p, id);
    if (i < 0) return;
    Block b = p->blocks[i];
    block_remove(p, id);
    b.page = page;
    i = slot_for(p, page, at < 0 ? 1 << 20 : at);
    memmove(p->blocks + i + 1, p->blocks + i, (size_t)(p->nblocks - i) * sizeof *p->blocks);
    p->blocks[i] = b;
    p->nblocks++;
}
static bool name_taken(const Project *p, const char *name) { for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].type == B_COMMAND && str_eq(p->blocks[i].name, name)) return true; return false; }
int command_number(const Project *p) { int n = 1; while (name_taken(p, tf("command-%d", n))) n++; return n; }
Block *block_duplicate(Project *p, u32 id) {
    int i = block_index(p, id);
    if (i < 0) return NULL;
    Block copy = p->blocks[i];
    int list[256], n = page_blocks(p, copy.page, list, 256), at = 0;
    for (int k = 0; k < n; k++) if (list[k] == i) at = k + 1;
    Block *b = block_add(p, copy.type, copy.page, at);
    copy.id = b->id;
    if (IS_WIDGET(copy.type)) { copy.x += 16; copy.y += 16; copy.name[0] = 0; }
    if (copy.type == B_COMMAND && copy.name[0]) {                              /* a command is called by its name */
        char name[32]; STR_SET(name, copy.name);
        for (int k = 2; name_taken(p, copy.name); k++) STR_SET(copy.name, tf("%.26s-%d", name, k));
    }
    *b = copy;
    return b;
}
static Block *add(Project *p, int page, int type, const char *title, const char *text, const char *button, const char *link, const char *items) {
    Block *b = block_add(p, type, page, -1);
    if (title) STR_SET(b->title, title);
    if (text) STR_SET(b->text, text);
    if (button) STR_SET(b->button, button);
    if (link) STR_SET(b->link, link);
    if (items) STR_SET(b->items, items);
    return b;
}

/* ---- pages and collections ------------------------------------------------------------- */
static bool is_site(const Project *p) { return p->kind == KIND_WEB || p->kind == KIND_MULTI; }
/* The address for a title, different from every page but `self`. */
static void page_slug(const Project *p, int self, const char *title, char slug[40]) {
    /* Files and folders every site has: a page called "Admin" must not replace the admin panel.
     * /login and /signup are for pages that hold such a form. */
    bool form = p->pages[self].feature == FEAT_AUTH;
    for (int i = 0; i < p->nblocks; i++) form |= p->blocks[i].page == self && p->blocks[i].type == B_AUTH;
    const char *fixed = form ? " admin record 404 api css js img " : " admin record 404 api css js img login signup ";
    str_set(slug, 40, to_slug(title));
    for (int k = 2;; k++) {
        bool taken = is_site(p) && strstr(fixed, tf(" %s ", slug));
        for (int i = 0; i < p->npages; i++) taken |= i != self && str_eq(p->pages[i].slug, slug);
        if (is_site(p) && !str_eq(p->pages[self].slug, slug)) taken |= override_find(p, tf("public/%s.html", slug)) != NULL;      /* a page the user wrote in Code */
        if (!taken) return;
        str_set(slug, 40, tf("%.32s-%d", to_slug(title), k));
    }
}
int page_add(Project *p, const char *title, int feature) {
    if (p->npages == MAX_PAGES) return MAX_PAGES - 1;
    Page *g = &p->pages[p->npages];
    *g = (Page){.nav = true, .feature = feature};
    STR_SET(g->title, title);
    page_slug(p, p->npages, p->npages ? title : "index", g->slug);
    return p->npages++;
}
void override_move(Project *p, const char *from, const char *to) {
    if (str_eq(from, to) || override_find(p, tf("public/%s.html", to))) return;
    for (int i = 0; i < p->nover; i++) if (str_eq(p->over[i].path, tf("public/%s.html", from))) { free(p->over[i].path); p->over[i].path = xstrdup(tf("public/%s.html", to)); return; }
}
void page_readdress(Project *p, int page) {
    if (!is_site(p) || page < 1 || page >= p->npages || p->pages[page].feature == FEAT_AUTH) return;      /* the start page is /, and every site links to /login and /signup */
    char old[48], slug[40];
    STR_SET(old, tf("/%s", p->pages[page].slug));
    page_slug(p, page, p->pages[page].title, slug);
    override_move(p, p->pages[page].slug, slug);
    STR_SET(p->pages[page].slug, slug);
    for (int i = 0; i < p->nblocks; i++) if (str_eq(p->blocks[i].link, old)) STR_SET(p->blocks[i].link, tf("/%s", slug));
}
bool link_broken(const Project *p, const Block *b) {
    const char *to = NULL;
    if (is_site(p) && (b->type == B_HERO || b->type == B_CTA || b->type == B_PRICING) && b->button[0] && b->link[0] == '/') to = b->link + 1;
    if (p->kind == KIND_GUI && b->type == B_BUTTON && str_starts(b->bind, "goto:")) to = b->bind + 5;
    if (!to || !*to || to[strspn(to, "abcdefghijklmnopqrstuvwxyz0123456789-")]) return false;             /* only addresses CTapJ itself hands out */
    for (int i = 0; i < p->npages; i++) if (str_eq(p->pages[i].slug, to)) return false;
    if (is_site(p) && (uses_auth(p) && (str_eq(to, "login") || str_eq(to, "signup") || str_eq(to, "admin")))) return false;
    const Override *own = override_find(p, tf("public/%s.html", to));                                    /* or a page the user wrote in Code */
    return !own || own->removed;
}
const Block *broken_links(const Project *p, int *count) {
    const Block *first = NULL;
    *count = 0;
    for (int i = 0; i < p->nblocks; i++) if (link_broken(p, &p->blocks[i])) { if (!first) first = &p->blocks[i]; ++*count; }
    return first;
}
void page_remove(Project *p, int page) {
    for (int i = p->nblocks; i-- > 0;) if (p->blocks[i].page == page) block_remove(p, p->blocks[i].id); else if (p->blocks[i].page > page) p->blocks[i].page--;
    memmove(p->pages + page, p->pages + page + 1, (size_t)(p->npages - page - 1) * sizeof(Page));
    p->npages--;
}
Collection *coll_find(Project *p, const char *name) { for (int i = 0; i < p->ncoll; i++) if (str_eq(p->coll[i].name, name)) return &p->coll[i]; return NULL; }
Collection *coll_add(Project *p, const char *label, int feature) {
    if (p->ncoll == MAX_COLL) return NULL;
    Collection *c = &p->coll[p->ncoll];
    *c = (Collection){.feature = feature, .create = ACC_USER};
    STR_SET(c->label, label);
    char name[32];
    STR_SET(name, to_snake(label));
    if (str_eq(name, "users")) STR_SET(name, "people");              /* reserved for accounts */
    for (int k = 2; coll_find(p, name); k++) STR_SET(name, tf("%.24s_%d", to_snake(label), k));
    STR_SET(c->name, name);
    p->ncoll++;
    return c;
}
void coll_remove(Project *p, int i) {
    char name[32];
    STR_SET(name, p->coll[i].name);
    for (int k = p->nblocks; k-- > 0;) if ((p->blocks[k].type == B_LIST || p->blocks[k].type == B_FORM) && str_eq(p->blocks[k].bind, name)) block_remove(p, p->blocks[k].id);
    memmove(p->coll + i, p->coll + i + 1, (size_t)(p->ncoll - i - 1) * sizeof(Collection));
    p->ncoll--;
    for (int k = 0; k < p->ncoll; k++) if (str_eq(p->coll[k].parent, name)) p->coll[k].parent[0] = 0;
}
static Collection *coll(Project *p, int feat, const char *label, const char *parent, int read, int create, const char *fields) {
    Collection *c = coll_find(p, to_snake(label));
    if (c) return c;
    if (!(c = coll_add(p, label, feat))) return NULL;
    c->read = read; c->create = create;
    STR_SET(c->parent, parent);
    for (int i = 0; *part(fields, i) && c->nf < COUNT(c->f); i++) {    /* "title:text!|body:long" - ! means required */
        const char *s = part(fields, i); size_t n = strcspn(s, ":");
        Field *f = &c->f[c->nf++];
        *f = (Field){.required = str_ends(s, "!")};
        STR_SET(f->name, tf("%.*s", (int)n, s));
        for (int t = 0; t < FT_COUNT; t++) if (str_starts(s + n + 1, FIELD_IDS[t])) f->type = t;
    }
    return c;
}
bool uses_data(const Project *p) { return (p->kind == KIND_WEB || p->kind == KIND_MULTI) && p->ncoll > 0; }
bool uses_auth(const Project *p) {
    if (p->kind != KIND_WEB && p->kind != KIND_MULTI) return false;
    if (p->features[FEAT_AUTH] || p->features[FEAT_ADMIN]) return true;
    for (int i = 0; i < p->ncoll; i++) if (p->coll[i].read != ACC_PUBLIC || p->coll[i].create != ACC_PUBLIC) return true;
    for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].type == B_AUTH) return true;
    return false;
}

/* ---- features: recipes for web and multi-platform apps ------------------------------------- */
static void feature_recipe(Project *p, int f) {
    int g;
    switch (f) {
    case FEAT_ABOUT:
        g = page_add(p, "About", f);
        add(p, g, B_HERO, "People first, then the product", "Tell your story in two or three sentences. Visitors want to know who they are dealing with.", "", "", NULL)->tone = 1;
        add(p, g, B_STATS, "", NULL, NULL, NULL, NULL);
        add(p, g, B_TEXT, "How it started", "Describe the problem that made you begin, and what you do differently today.", NULL, NULL, NULL);
        break;
    case FEAT_SERVICES:
        g = page_add(p, "Services", f);
        add(p, g, B_FEATURES, "What we do", "", NULL, NULL, "Planning|We listen first, then propose a clear scope and price.\nDelivery|Small steps, visible every week.\nSupport|A real person answers when something breaks.");
        add(p, g, B_PRICING, NULL, NULL, NULL, "/contact", NULL);
        add(p, g, B_FAQ, NULL, NULL, NULL, NULL, NULL);
        break;
    case FEAT_CONTACT:
        coll(p, f, "Messages", "", ACC_ADMIN, ACC_PUBLIC, "name:text!|email:email!|message:long!");
        g = page_add(p, "Contact", f);
        STR_SET(add(p, g, B_FORM, "Write to us", "We reply by email.", "Send message", NULL, NULL)->bind, "messages");
        break;
    case FEAT_AUTH:
        g = page_add(p, "Login", f); p->pages[g].nav = false;
        STR_SET(add(p, g, B_AUTH, "Welcome back", "", "Log in", NULL, NULL)->bind, "login");
        g = page_add(p, "Signup", f); p->pages[g].nav = false;
        STR_SET(add(p, g, B_AUTH, "Create your account", "The first account becomes the administrator.", "Sign up", NULL, NULL)->bind, "signup");
        break;
    case FEAT_BLOG:
        coll(p, f, "Posts", "", ACC_PUBLIC, ACC_ADMIN, "title:text!|summary:text|body:long!");
        g = page_add(p, "Blog", f);
        STR_SET(add(p, g, B_LIST, "Latest posts", "", NULL, NULL, NULL)->bind, "posts");
        break;
    case FEAT_COMMENTS:
        feature_set(p, FEAT_BLOG, true);
        coll(p, f, "Comments", "posts", ACC_PUBLIC, ACC_USER, "body:long!");
        break;
    case FEAT_FORUM:
        coll(p, f, "Threads", "", ACC_PUBLIC, ACC_USER, "title:text!|body:long!");
        coll(p, f, "Replies", "threads", ACC_PUBLIC, ACC_USER, "body:long!");
        g = page_add(p, "Forum", f);
        STR_SET(add(p, g, B_LIST, "Discussions", "Newest first", NULL, NULL, NULL)->bind, "threads");
        STR_SET(add(p, g, B_FORM, "Start a thread", "", "Post thread", NULL, NULL)->bind, "threads");
        break;
    case FEAT_CATALOG:
        coll(p, f, "Products", "", ACC_PUBLIC, ACC_ADMIN, "name:text!|price:number|description:long|link:url");
        coll(p, f, "Enquiries", "", ACC_ADMIN, ACC_PUBLIC, "product:text!|email:email!|question:long!");
        g = page_add(p, "Products", f);
        STR_SET(add(p, g, B_LIST, "Our products", "", NULL, NULL, NULL)->bind, "products");
        STR_SET(add(p, g, B_FORM, "Ask about a product", "", "Send enquiry", NULL, NULL)->bind, "enquiries");
        break;
    case FEAT_TICKETS:
        coll(p, f, "Tickets", "", ACC_OWNER, ACC_USER, "subject:text!|details:long!|urgent:bool");
        coll(p, f, "Answers", "tickets", ACC_USER, ACC_USER, "body:long!");
        g = page_add(p, "Tickets", f);
        STR_SET(add(p, g, B_LIST, "Your tickets", "Only you and the support team can see these.", NULL, NULL, NULL)->bind, "tickets");
        STR_SET(add(p, g, B_FORM, "Open a ticket", "", "Send ticket", NULL, NULL)->bind, "tickets");
        break;
    case FEAT_EVENTS:
        coll(p, f, "Events", "", ACC_PUBLIC, ACC_ADMIN, "title:text!|date:date!|place:text|details:long");
        coll(p, f, "Registrations", "events", ACC_ADMIN, ACC_PUBLIC, "name:text!|email:email!");
        g = page_add(p, "Events", f);
        STR_SET(add(p, g, B_LIST, "Upcoming events", "", NULL, NULL, NULL)->bind, "events");
        break;
    case FEAT_CONTACTS: {
        int acc = p->kind == KIND_MULTI ? ACC_PUBLIC : ACC_USER;       /* a local app has one user: no login needed */
        coll(p, f, "Contacts", "", acc, acc, "name:text!|company:text|email:email|phone:text|notes:long");
        g = page_add(p, "Contacts", f);
        STR_SET(add(p, g, B_LIST, "Contacts", "", NULL, NULL, NULL)->bind, "contacts");
        STR_SET(add(p, g, B_FORM, "Add a contact", "", "Save contact", NULL, NULL)->bind, "contacts");
        break; }
    case FEAT_ADMIN: feature_set(p, FEAT_AUTH, true); break;            /* the panel itself is a generated page */
    }
}
void feature_set(Project *p, int f, bool on) {
    if (p->features[f] == on) return;
    p->features[f] = on;
    if (on) { feature_recipe(p, f); return; }
    if (f == FEAT_BLOG) feature_set(p, FEAT_COMMENTS, false);
    if (f == FEAT_AUTH) feature_set(p, FEAT_ADMIN, false);
    for (int i = p->npages; i-- > 1;) if (p->pages[i].feature == f) page_remove(p, i);
    for (int i = p->ncoll; i-- > 0;) if (p->coll[i].feature == f) coll_remove(p, i);
}

enum { TOOLS_PAGE = 99 };                                  /* Page.feature of the page that collects the tools */
/* ---- abilities: a command, a tool block or a whole window screen, depending on the kind --------- */
static Block *put(Project *p, int page, int type, float x, float y, float w, float h) {
    Block *b = block_add(p, type, page, -1);
    b->x = x; b->y = y; b->w = w; b->h = h;
    b->title[0] = b->text[0] = b->items[0] = 0;
    return b;
}
static void ability_screen(Project *p, int a) {
    const AbilityInfo *ab = &ABILITIES[a];
    int g = page_add(p, ab->name, 100 + a);
    const float cw = (float)p->win_w - 200, W = cw - 56;
    float y = 24;
    Block *b;
    #define PUT(t, X, Y, WW, HH) (b = put(p, g, t, X, Y, WW, HH))
    STR_SET(PUT(B_HEADING, 28, y, W, 34)->title, ab->name); y += 36;
    STR_SET(PUT(B_LABEL, 28, y, W, 22)->title, ab->blurb); y += 36;
    const char *open_target = NULL;
    for (int i = 0; i < COUNT(ab->params) && ab->params[i];) {
        const char *d = ab->params[i], *type = part(d, 2);
        if (str_eq(type, "long")) {
            STR_SET(PUT(B_LABEL, 28, y, W, 20)->title, part(d, 1)); y += 22;
            PUT(B_AREA, 28, y, W, str_eq(part(d, 0), "headers") ? 56 : 110); b->grow_w = true;
            STR_SET(b->name, part(d, 0)); STR_SET(b->text, part(d, 3));
            if (!open_target && str_eq(b->name, "text")) open_target = "text";
            y += b->h + 12; i++;
            continue;
        }
        int n = 1;                                                       /* short parameters share a row, two at most */
        if (i + 1 < COUNT(ab->params) && ab->params[i + 1] && !str_eq(part(ab->params[i + 1], 2), "long")) n = 2;
        bool narrow = str_starts(type, "choice");
        for (int k = 0; k < n; k++) {
            d = ab->params[i + k]; type = part(d, 2);
            float w0 = n == 1 ? W : narrow ? 130 : (W - 16) / 2, x = 28 + (k ? w0 + 16 : 0), w = k ? W - w0 - 16 : w0;
            bool yes = str_eq(type, "yesno");
            if (yes) { STR_SET(PUT(B_CHECK, x, y + 26, w, 26)->title, part(d, 1)); }
            else {
                STR_SET(PUT(B_LABEL, x, y, w, 20)->title, part(d, 1));
                if (str_starts(type, "choice:")) {
                    PUT(B_SELECT, x, y + 22, w, 34);
                    const char *c = type + 7; int o = 0;
                    while (*c && o < (int)sizeof b->items - 1) { b->items[o++] = *c == ',' ? '\n' : *c; c++; }
                    b->items[o] = 0;
                } else { PUT(B_INPUT, x, y + 22, w, 34); b->grow_w = k == n - 1; }
                STR_SET(b->text, part(d, 3));
            }
            STR_SET(b->name, part(d, 0));
        }
        i += n; y += 68;
    }
    y += 2;
    PUT(B_BUTTON, 28, y, 120, 36); STR_SET(b->title, "Run"); STR_SET(b->bind, tf("run:%s", ab->id)); b->tone = 2;
    float x = 160;
    if (open_target) { PUT(B_BUTTON, x, y, 120, 36); STR_SET(b->title, "Open file"); STR_SET(b->bind, tf("open:%s", open_target)); x += 132; }
    PUT(B_BUTTON, x, y, 120, 36); STR_SET(b->title, "Save result"); STR_SET(b->bind, "save:output");
    y += 50;
    PUT(B_AREA, 28, y, W, MAX(120, (float)p->win_h - y - 24)); b->grow_w = b->grow_h = true; STR_SET(b->name, "output");
    #undef PUT
}
void ability_set(Project *p, int a, bool on) {
    if (a < 0 || p->abil[a] == on) return;
    p->abil[a] = on;
    const AbilityInfo *ab = &ABILITIES[a];
    if (!on) {
        for (int i = p->npages; i-- > 0;) if (p->pages[i].feature == 100 + a && p->npages > 1) page_remove(p, i);
        for (int i = p->nblocks; i-- > 0;) if (str_eq(p->blocks[i].bind, ab->id) || str_eq(p->blocks[i].bind, tf("run:%s", ab->id))) block_remove(p, p->blocks[i].id);
        for (int i = p->npages; i-- > 1;) { int any; if (p->pages[i].feature == TOOLS_PAGE && !page_blocks(p, i, &any, 1)) page_remove(p, i); }      /* the last tool takes its page along */
        return;
    }
    if (p->kind == KIND_GUI) {
        if (p->npages == 1 && p->pages[0].feature == -2) page_remove(p, 0);          /* replace the placeholder screen */
        ability_screen(p, a);
        return;
    }
    if (p->kind == KIND_WEB || p->kind == KIND_MULTI) {
        int g = -1;
        for (int i = 0; i < p->npages; i++) if (p->pages[i].feature == TOOLS_PAGE || str_eq(p->pages[i].title, "Tools")) g = i;
        if (g < 0) g = page_add(p, "Tools", TOOLS_PAGE);
        Block *b = add(p, g, B_TOOL, ab->name, ab->blurb, "Run", NULL, NULL);
        STR_SET(b->bind, ab->id);
        return;
    }
    Buf it = {0};
    for (int i = 0; i < COUNT(ab->params) && ab->params[i]; i++) buf_printf(&it, "%s%s", i ? "\n" : "", ab->params[i]);
    Block *b = add(p, 0, B_COMMAND, ab->name, ab->blurb, NULL, "", it.p ? it.p : "");
    buf_free(&it);
    STR_SET(b->bind, ab->id);
    char name[32];
    STR_SET(name, to_slug(ab->id));
    STR_SET(b->name, name);
}

/* ---- lifetime ------------------------------------------------------------------------------------------ */
static void base_design(Project *p) {
    if (p->kind == KIND_GUI) {
        int g = page_add(p, "Main", -2);
        Block *b = block_add(p, B_HEADING, g, -1); STR_SET(b->title, p->name); b->w = 400;
        b = block_add(p, B_LABEL, g, -1); STR_SET(b->title, "Drag controls from the left to build this window."); b->y = 68; b->w = 420;
    } else if (p->kind == KIND_CLI || p->kind == KIND_TUI) page_add(p, "Commands", -1);
    else {
        int g = page_add(p, "Home", -1);
        add(p, g, B_HERO, p->tagline[0] ? p->tagline : NULL, p->about[0] ? p->about : NULL, NULL, NULL, NULL);
        add(p, g, B_FEATURES, "Why people choose us", "", NULL, NULL, "Clear|You always know what happens next.\nFast|Pages open instantly, on any connection.\nYours|Your data stays on your own server.");
    }
}
static void finish_home(Project *p) {                      /* point the home page buttons at pages that exist */
    if (p->kind != KIND_WEB && p->kind != KIND_MULTI) return;
    const char *best = NULL, *want[] = {"contact", "products", "events", "tickets", "forum", "contacts", "tools", "blog", "signup"};
    for (int k = 0; k < COUNT(want) && !best; k++) for (int i = 0; i < p->npages; i++) if (str_eq(p->pages[i].slug, want[k])) best = p->pages[i].slug;
    if (!best) return;
    const char *label = str_eq(best, "contact") ? "Contact us" : tf("Open %s", best);
    for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].page == 0 && p->blocks[i].type == B_HERO) { STR_SET(p->blocks[i].link, tf("/%s", best)); STR_SET(p->blocks[i].button, label); }
    if (p->kind == KIND_WEB) add(p, 0, B_CTA, NULL, NULL, label, tf("/%s", best), NULL);
}
void project_init(Project *p) {
    *p = (Project){.port = 8080, .license = 0, .targets = 63, .opts = OPT_DOCKER | OPT_CI | OPT_LAUNCHER, .win_w = 920, .win_h = 680, .radius = 8};
    STR_SET(p->name, "My App"); STR_SET(p->tagline, "Say what it does in one line"); STR_SET(p->version, "1.0.0"); STR_SET(p->app_id, "com.example.myapp");
    STR_SET(p->db_host, "127.0.0.1"); STR_SET(p->db_name, "my_app"); STR_SET(p->font_head, "Inter"); STR_SET(p->font_body, "Inter");
    p->primary = RGB(PALETTES[0].primary); p->accent = RGB(PALETTES[0].accent); p->bg = RGB(PALETTES[0].bg); p->fg = RGB(PALETTES[0].fg);
    base_design(p);
}
void project_free(Project *p) {
    for (int i = 0; i < p->nassets; i++) { buf_free(&p->assets[i].data); image_free(&p->assets[i].img); }
    for (int i = 0; i < p->nover; i++) { free(p->over[i].path); free(p->over[i].text); }
    free(p->assets); free(p->over); free(p->blocks);
    *p = (Project){0};
}
void project_fix(Project *p) {
    p->kind = CLAMP(p->kind, 0, KIND_COUNT - 1); p->lang = CLAMP(p->lang, 0, LANG_COUNT - 1); p->db = CLAMP(p->db, 0, DB_COUNT - 1); p->cfg = CLAMP(p->cfg, 0, CFG_COUNT - 1);
    p->lang_ver = CLAMP(p->lang_ver, 0, LANGS[p->lang].nv - 1); p->db_ver = CLAMP(p->db_ver, 0, DBS[p->db].nv - 1);
    p->license = CLAMP(p->license, 0, NLICENSES - 1); p->port = CLAMP(p->port, 1, 65535); p->radius = CLAMP(p->radius, 0, 28);
    p->win_w = CLAMP(p->win_w, 480, 1600); p->win_h = CLAMP(p->win_h, 320, 1200);
    if (!(p->targets & 63)) p->targets = 63;
    if (!p->name[0]) STR_SET(p->name, "My App");
    if (!p->db_port) p->db_port = DBS[p->db].port;
    if (!p->db_user[0]) STR_SET(p->db_user, DBS[p->db].user);
    if (p->npages == 0) base_design(p);
    for (int i = 0; i < p->nblocks; i++) p->blocks[i].page = CLAMP(p->blocks[i].page, 0, p->npages - 1);
}
void project_set_kind(Project *p, int kind) {
    if (p->kind == kind) return;
    bool feats[FEAT_COUNT], ab[MAX_ABIL];
    memcpy(feats, p->features, sizeof feats); memcpy(ab, p->abil, sizeof ab);
    bool was_web = p->kind == KIND_WEB || p->kind == KIND_MULTI, web = kind == KIND_WEB || kind == KIND_MULTI;
    p->kind = kind; p->nblocks = p->npages = p->ncoll = 0;
    memset(p->features, 0, sizeof p->features); memset(p->abil, 0, sizeof p->abil);
    base_design(p);
    if (web && was_web) for (int i = 0; i < FEAT_COUNT; i++) feature_set(p, i, feats[i]);
    for (int i = 0; i < NABILITIES; i++) if (ab[i] && !(kind == KIND_WEB && ABILITIES[i].local)) ability_set(p, i, true);
    if (web && !was_web) { p->opts |= OPT_DOCKER; if (kind == KIND_WEB) feature_set(p, FEAT_CONTACT, true); }
    if (!web) p->db = DB_FILE;
    finish_home(p);
    project_fix(p);
}
void project_example(Project *p, int e) {
    const Example *x = &EXAMPLES[e];
    project_free(p); project_init(p);
    p->nblocks = p->npages = 0;
    STR_SET(p->name, x->name); STR_SET(p->tagline, x->tagline); STR_SET(p->about, x->blurb); STR_SET(p->db_name, to_snake(x->name));
    STR_SET(p->app_id, tf("com.example.%s", to_snake(x->name)));
    p->kind = x->kind; p->lang = x->lang; p->db = x->db; p->db_port = 0; p->db_user[0] = 0;
    const Palette *c = &PALETTES[x->palette];
    p->primary = RGB(c->primary); p->accent = RGB(c->accent); p->bg = RGB(c->bg); p->fg = RGB(c->fg);
    STR_SET(p->font_head, x->head); STR_SET(p->font_body, x->body);
    base_design(p);
    const char *sets[2] = {x->features, x->abilities};
    for (int s = 0; s < 2; s++) for (const char *w = sets[s]; *w;) {
        size_t n = strcspn(w, " ");
        const char *id = tf("%.*s", (int)n, w);
        if (s) ability_set(p, ability_index(id), true);
        else for (int i = 0; i < FEAT_COUNT; i++) if (str_eq(FEATURES[i].id, id)) feature_set(p, i, true);
        w += n; w += strspn(w, " ");
    }
    finish_home(p);
    project_fix(p);
}

/* ---- pictures and hand-edited files -------------------------------------------------------------------------- */
Asset *asset_find(Project *p, const char *name) { for (int i = 0; i < p->nassets && *name; i++) if (str_eq(p->assets[i].name, name)) return &p->assets[i]; return NULL; }
static Asset *asset_put(Project *p, const char *name, const void *data, size_t n, const char **err) {
    Image im;
    if (!image_decode(data, n, &im, err)) return NULL;
    Asset *a = asset_find(p, name);
    if (a) { buf_free(&a->data); image_free(&a->img); }
    else { p->assets = xrealloc(p->assets, (size_t)(p->nassets + 1) * sizeof *p->assets); a = &p->assets[p->nassets++]; *a = (Asset){0}; STR_SET(a->name, name); }
    buf_add(&a->data, data, n);
    a->img = im;
    return a;
}
const char *asset_add(Project *p, const char *file, const char **err) {
    Buf b = {0};
    if (!file_read(file, &b)) { *err = "This file could not be opened."; buf_free(&b); return NULL; }
    if (b.n > 12u << 20) { *err = "Pictures can be up to 12 MB."; buf_free(&b); return NULL; }
    const char *ext = path_ext(file), *base = path_base(file);
    const char *stem = to_slug(tf("%.*s", (int)(strlen(base) - (*ext ? strlen(ext) + 1 : 0)), base)), *end = *ext ? to_slug(ext) : "png";
    char name[64];
    STR_SET(name, tf("%.40s.%s", stem, end));
    for (int k = 2;; k++) {                                  /* two folders can both hold an "image.png" */
        const Asset *old = asset_find(p, name);
        if (!old || (old->data.n == b.n && !memcmp(old->data.p, b.p, b.n))) break;
        STR_SET(name, tf("%.36s-%d.%s", stem, k, end));
    }
    Asset *a = asset_put(p, name, b.p, b.n, err);
    buf_free(&b);
    return a ? a->name : NULL;
}
const Override *override_find(const Project *p, const char *path) { for (int i = 0; i < p->nover; i++) if (str_eq(p->over[i].path, path)) return &p->over[i]; return NULL; }
void override_clear(Project *p, const char *path) {
    for (int i = 0; i < p->nover; i++) if (str_eq(p->over[i].path, path)) {
        free(p->over[i].path); free(p->over[i].text);
        p->over[i] = p->over[--p->nover];
        return;
    }
}
void override_set(Project *p, const char *path, const char *text, size_t n, bool removed) {
    char *np = xstrdup(path), *nt = xstrndup(text, n);              /* copy first: the arguments may point into the old entry */
    override_clear(p, np);
    p->over = xrealloc(p->over, (size_t)(p->nover + 1) * sizeof *p->over);
    p->over[p->nover++] = (Override){np, nt, n, removed};
}

/* ---- storage: one table per struct says how each member maps to JSON -------------------------------------------- */
typedef enum { T_STR, T_INT, T_BOOL, T_FLOAT, T_COL } MType;
typedef struct { const char *key; MType t; size_t off, size; } Member;
#define MS(T, f) {#f, T_STR, offsetof(T, f), sizeof(((T *)0)->f)}
#define MI(T, f) {#f, T_INT, offsetof(T, f), 0}
#define MB(T, f) {#f, T_BOOL, offsetof(T, f), 0}
#define MF(T, f) {#f, T_FLOAT, offsetof(T, f), 0}
#define MC(T, f) {#f, T_COL, offsetof(T, f), 0}
static const Member M_PROJ[] = {
    MS(Project, name), MS(Project, tagline), MS(Project, about), MS(Project, author), MS(Project, email), MS(Project, version), MS(Project, app_id), MS(Project, website), MI(Project, license),
    MI(Project, kind), MI(Project, lang), MI(Project, lang_ver), MI(Project, db), MI(Project, db_ver), MI(Project, cfg), MI(Project, opts), MI(Project, targets), MI(Project, port),
    MS(Project, db_host), MS(Project, db_name), MS(Project, db_user), MI(Project, db_port), MC(Project, primary), MC(Project, accent), MC(Project, bg), MC(Project, fg),
    MS(Project, font_head), MS(Project, font_body), MI(Project, radius), MS(Project, logo), MI(Project, win_w), MI(Project, win_h), MI(Project, next_id)};
static const Member M_PAGE[] = {MS(Page, title), MS(Page, slug), MB(Page, nav), MI(Page, feature)};
static const Member M_COLL[] = {MS(Collection, name), MS(Collection, label), MS(Collection, parent), MI(Collection, read), MI(Collection, create), MI(Collection, feature)};
static const Member M_FIELD[] = {MS(Field, name), MI(Field, type), MB(Field, required)};
static const Member M_BLOCK[] = {MI(Block, type), MI(Block, page), MI(Block, align), MI(Block, tone), MI(Block, id), MF(Block, x), MF(Block, y), MF(Block, w), MF(Block, h), MB(Block, grow_w), MB(Block, grow_h),
    MS(Block, name), MS(Block, title), MS(Block, text), MS(Block, button), MS(Block, link), MS(Block, items), MS(Block, bind)};

static void write_members(Buf *o, const void *s, const Member *m, int n) {
    bool first = true;
    for (int i = 0; i < n; i++) {
        const char *q = (const char *)s + m[i].off;
        if (m[i].t == T_STR && !*q) continue;                              /* empty text is the default */
        buf_printf(o, "%s\"%s\":", first ? "" : ",", m[i].key); first = false;
        switch (m[i].t) {
        case T_STR: json_quote(o, q, strlen(q)); break;
        case T_INT: buf_printf(o, "%d", *(const int *)(const void *)q); break;
        case T_BOOL: buf_puts(o, *(const bool *)q ? "true" : "false"); break;
        case T_FLOAT: buf_printf(o, "%d", (int)*(const float *)(const void *)q); break;
        case T_COL: buf_printf(o, "\"#%06X\"", *(const u32 *)(const void *)q & 0xFFFFFF); break;
        }
    }
}
static void read_members(const JNode *j, void *s, const Member *m, int n) {
    for (int i = 0; i < n; i++) {
        char *q = (char *)s + m[i].off;
        const JNode *v = json_get(j, m[i].key);
        if (!v) continue;
        switch (m[i].t) {
        case T_STR: if (v->type == J_STR) str_set(q, m[i].size, v->str); break;
        case T_INT: *(int *)(void *)q = (int)v->num; break;
        case T_BOOL: *(bool *)q = v->num != 0; break;
        case T_FLOAT: *(float *)(void *)q = (float)v->num; break;
        case T_COL: if (v->type == J_STR) col_parse(v->str, (Color *)(void *)q); break;
        }
    }
}
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static void b64_write(Buf *o, const u8 *d, size_t n) {
    for (size_t i = 0; i < n; i += 3) {
        u32 v = (u32)d[i] << 16 | (i + 1 < n ? (u32)d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        char c[4] = {B64[v >> 18], B64[v >> 12 & 63], i + 1 < n ? B64[v >> 6 & 63] : '=', i + 2 < n ? B64[v & 63] : '='};
        buf_add(o, c, 4);
    }
}
static void b64_read(Buf *o, const char *s) {
    u32 v = 0; int k = 0;
    for (; *s && *s != '='; s++) {
        const char *p = strchr(B64, *s);
        if (!p) continue;
        v = v << 6 | (u32)(p - B64);
        if (++k % 4 == 0) { char c[3] = {(char)(v >> 16), (char)(v >> 8), (char)v}; buf_add(o, c, 3); v = 0; }
    }
    if (k % 4 == 2) buf_putc(o, (char)(v >> 4));
    if (k % 4 == 3) { buf_putc(o, (char)(v >> 10)); buf_putc(o, (char)(v >> 2)); }
}
static bool asset_used(const Project *p, const char *name) {
    if (str_eq(p->logo, name)) return true;
    for (int i = 0; i < p->nblocks; i++) if ((p->blocks[i].type == B_IMAGE || p->blocks[i].type == B_HERO) && str_eq(p->blocks[i].items, name)) return true;
    return false;
}
void project_write(const Project *p, Buf *o, bool full) {
    buf_puts(o, "{\"ctapj\":1,"); write_members(o, p, M_PROJ, COUNT(M_PROJ));
    buf_puts(o, ",\n\"features\":[");
    bool c = false;
    for (int i = 0; i < FEAT_COUNT; i++) if (p->features[i]) { buf_printf(o, "%s\"%s\"", c ? "," : "", FEATURES[i].id); c = true; }
    buf_puts(o, "],\n\"abilities\":["); c = false;
    for (int i = 0; i < NABILITIES; i++) if (p->abil[i]) { buf_printf(o, "%s\"%s\"", c ? "," : "", ABILITIES[i].id); c = true; }
    buf_puts(o, "],\n\"pages\":[");
    for (int i = 0; i < p->npages; i++) { buf_puts(o, i ? ",{" : "{"); write_members(o, &p->pages[i], M_PAGE, COUNT(M_PAGE)); buf_putc(o, '}'); }
    buf_puts(o, "],\n\"collections\":[");
    for (int i = 0; i < p->ncoll; i++) {
        buf_puts(o, i ? ",\n{" : "{"); write_members(o, &p->coll[i], M_COLL, COUNT(M_COLL)); buf_puts(o, ",\"fields\":[");
        for (int k = 0; k < p->coll[i].nf; k++) { buf_puts(o, k ? ",{" : "{"); write_members(o, &p->coll[i].f[k], M_FIELD, COUNT(M_FIELD)); buf_putc(o, '}'); }
        buf_puts(o, "]}");
    }
    buf_puts(o, "],\n\"blocks\":[");
    for (int i = 0; i < p->nblocks; i++) { buf_puts(o, i ? ",\n{" : "{"); write_members(o, &p->blocks[i], M_BLOCK, COUNT(M_BLOCK)); buf_putc(o, '}'); }
    buf_putc(o, ']');
    if (full) {
        buf_puts(o, ",\n\"assets\":[");
        c = false;                                                      /* replaced pictures are only kept for undo */
        for (int i = 0; i < p->nassets; i++) if (asset_used(p, p->assets[i].name)) { buf_puts(o, c ? ",{\"name\":" : "{\"name\":"); c = true; json_quote(o, p->assets[i].name, strlen(p->assets[i].name)); buf_puts(o, ",\"data\":\""); b64_write(o, (u8 *)p->assets[i].data.p, p->assets[i].data.n); buf_puts(o, "\"}"); }
        buf_puts(o, "],\n\"edited\":[");
        for (int i = 0; i < p->nover; i++) { buf_puts(o, i ? ",\n{\"path\":" : "{\"path\":"); json_quote(o, p->over[i].path, strlen(p->over[i].path)); buf_printf(o, ",\"removed\":%s,\"text\":", p->over[i].removed ? "true" : "false"); json_quote(o, p->over[i].text, p->over[i].n); buf_putc(o, '}'); }
        buf_putc(o, ']');
    }
    buf_puts(o, "}\n");
}
/* A project file can come from somebody else. Nothing in it may name a file outside the
 * folder the app is generated into. */
static bool stays_inside(const JNode *j) {
    static const char *const lists[][2] = {{"pages", "slug"}, {"assets", "name"}, {"edited", "path"}};
    for (int i = 0; i < COUNT(lists); i++) {
        const JNode *a = json_get(j, lists[i][0]);
        for (const JNode *c = a ? a->child : NULL; c; c = c->next) if (!path_inside(json_str(c, lists[i][1], "-"))) return false;
    }
    return true;
}
bool project_read(Project *p, const char *s, size_t n, const char **err) {
    JMem *mem; JError e;
    const JNode *j = json_parse(s, n, &mem, &e);
    if (!j || !json_get(j, "ctapj")) { *err = "This is not a CTapJ project file."; json_free(mem); return false; }
    if (!stays_inside(j)) { *err = "This project was not opened: it names files outside its own folder."; json_free(mem); return false; }
    bool full = json_get(j, "assets") != NULL;
    Project q;
    project_init(&q);
    q.npages = q.nblocks = 0;
    if (!full) { q.assets = p->assets; q.nassets = p->nassets; q.over = p->over; q.nover = p->nover; p->assets = NULL; p->over = NULL; p->nassets = p->nover = 0; }   /* undo snapshot: keep pictures and edits */
    q.logo[0] = 0;
    read_members(j, &q, M_PROJ, COUNT(M_PROJ));
    const JNode *a = json_get(j, "features");
    for (const JNode *c = a ? a->child : NULL; c; c = c->next) for (int i = 0; i < FEAT_COUNT; i++) if (c->str && str_eq(c->str, FEATURES[i].id)) q.features[i] = true;
    a = json_get(j, "abilities");
    for (const JNode *c = a ? a->child : NULL; c; c = c->next) { int i = c->str ? ability_index(c->str) : -1; if (i >= 0) q.abil[i] = true; }
    a = json_get(j, "pages");
    for (const JNode *c = a ? a->child : NULL; c && q.npages < MAX_PAGES; c = c->next) { q.pages[q.npages] = (Page){0}; read_members(c, &q.pages[q.npages++], M_PAGE, COUNT(M_PAGE)); }
    a = json_get(j, "collections");
    for (const JNode *c = a ? a->child : NULL; c && q.ncoll < MAX_COLL; c = c->next) {
        Collection *k = &q.coll[q.ncoll++];
        *k = (Collection){0};
        read_members(c, k, M_COLL, COUNT(M_COLL));
        k->read = CLAMP(k->read, 0, ACC_COUNT - 1); k->create = CLAMP(k->create, 0, ACC_COUNT - 1);
        const JNode *fs = json_get(c, "fields");
        for (const JNode *f = fs ? fs->child : NULL; f && k->nf < COUNT(k->f); f = f->next) { read_members(f, &k->f[k->nf], M_FIELD, COUNT(M_FIELD)); k->f[k->nf].type = CLAMP(k->f[k->nf].type, 0, FT_COUNT - 1); k->nf++; }
    }
    a = json_get(j, "blocks");
    for (const JNode *c = a ? a->child : NULL; c; c = c->next) {
        int t = (int)json_num(c, "type", -1);
        if (t < 0 || t >= B_COUNT) continue;
        Block *b = block_add(&q, t, (int)json_num(c, "page", 0), -1);           /* its own page, or later pages end up in reverse order */
        u32 id = b->id;
        *b = (Block){.id = id};
        read_members(c, b, M_BLOCK, COUNT(M_BLOCK));
        q.next_id = MAX(q.next_id, b->id);
    }
    if (full) {
        a = json_get(j, "assets");
        for (const JNode *c = a ? a->child : NULL; c; c = c->next) { Buf d = {0}; const char *e2; b64_read(&d, json_str(c, "data", "")); if (d.n) asset_put(&q, json_str(c, "name", "picture.png"), d.p, d.n, &e2); buf_free(&d); }
        a = json_get(j, "edited");
        for (const JNode *c = a ? a->child : NULL; c; c = c->next) { const JNode *t = json_get(c, "text"); if (t && t->type == J_STR) override_set(&q, json_str(c, "path", "file.txt"), t->str, t->len, json_num(c, "removed", 0) != 0); }
    }
    json_free(mem);
    project_fix(&q);
    project_free(p);
    *p = q;
    return true;
}
bool project_save(const Project *p, const char *path) {
    Buf b = {0};
    project_write(p, &b, true);
    bool ok = file_write(path, b.p, b.n);
    buf_free(&b);
    return ok;
}
bool project_load(Project *p, const char *path, const char **err) {
    Buf b = {0};
    if (!file_read(path, &b)) { *err = "This file could not be opened."; buf_free(&b); return false; }
    bool ok = project_read(p, b.p ? b.p : "", b.n, err);
    buf_free(&b);
    return ok;
}
