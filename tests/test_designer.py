#!/usr/bin/env python3
"""Editing a project the way the screens do it: pages, links, commands, tools, pictures.

These functions have no command line, so a small C program is compiled against the
objects of the last build.

    ./run.sh --build-only && tests/test_designer.py
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = r"""
#include "assets.h"
#include "catalog.h"
#include "codec.h"
#include "gen.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
static int bad;
#define CHECK(x) do { if (!(x)) { printf("    FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)
static Block *first(Project *p, int type) { for (int i = 0; i < p->nblocks; i++) if (p->blocks[i].type == type) return &p->blocks[i]; return NULL; }
static int page_of(Project *p, const char *slug) { for (int i = 0; i < p->npages; i++) if (str_eq(p->pages[i].slug, slug)) return i; return -1; }

static void pages(void) {
    Project p = {0};
    int n, any;
    project_example(&p, 0);                                       /* company website: the start page links to /contact */
    CHECK(str_eq(first(&p, B_HERO)->link, "/contact") && !broken_links(&p, &n) && n == 0);
    int c = page_of(&p, "contact");
    STR_SET(p.pages[c].title, "Get in touch"); page_readdress(&p, c);
    CHECK(str_eq(p.pages[c].slug, "get-in-touch") && str_eq(first(&p, B_HERO)->link, "/get-in-touch") && !broken_links(&p, &n));
    STR_SET(p.pages[c].title, "About"); page_readdress(&p, c);
    CHECK(str_eq(p.pages[c].slug, "about-2"));                    /* taken by another page */
    STR_SET(p.pages[c].title, "Admin"); page_readdress(&p, c);
    CHECK(str_eq(p.pages[c].slug, "admin-2"));                    /* a page every site has */
    int l = page_of(&p, "login");
    STR_SET(p.pages[l].title, "Come in"); page_readdress(&p, l);
    CHECK(str_eq(p.pages[l].slug, "login"));                      /* the scripts of every site link here */
    STR_SET(p.pages[0].title, "Start"); page_readdress(&p, 0);
    CHECK(str_eq(p.pages[0].slug, "index"));
    feature_set(&p, FEAT_CONTACT, false);
    const Block *b = broken_links(&p, &n);
    CHECK(b && n == 3 && str_eq(b->link, "/admin-2"));            /* hero, call to action, pricing */
    override_set(&p, "public/admin-2.html", "mine", 4, false);
    CHECK(!broken_links(&p, &n));
    CHECK(str_eq(p.pages[page_add(&p, "Record", -1)].slug, "record-2") && str_eq(p.pages[page_add(&p, "Record", -1)].slug, "record-3"));

    ability_set(&p, ability_index("url_encode"), true);
    int t = page_of(&p, "tools");
    CHECK(t > 0);
    STR_SET(p.pages[t].title, "Helpers"); page_readdress(&p, t);
    ability_set(&p, ability_index("hash_text"), true);            /* joins the renamed page */
    CHECK(page_of(&p, "tools") < 0 && page_blocks(&p, t, (int[8]){0}, 8) == 2);
    ability_set(&p, ability_index("url_encode"), false);
    CHECK(page_of(&p, "helpers") == t);
    ability_set(&p, ability_index("hash_text"), false);           /* the empty page goes with the last tool */
    CHECK(page_of(&p, "helpers") < 0 && page_blocks(&p, 0, &any, 1) == 1);
    project_free(&p);

    project_init(&p); project_set_kind(&p, KIND_GUI);
    ability_set(&p, ability_index("url_encode"), true); ability_set(&p, ability_index("hash_text"), true);
    Block *go = block_add(&p, B_BUTTON, 0, -1);
    STR_SET(go->bind, tf("goto:%s", p.pages[1].slug));
    CHECK(!broken_links(&p, &n));
    page_remove(&p, 1);
    CHECK(broken_links(&p, &n) && n == 1);
    project_free(&p);
}
static void edited_pages(void) {
    Project p = {0};
    project_init(&p);
    int g = page_add(&p, "New page", -1);
    override_set(&p, "public/new-page.html", "mine", 4, false);
    STR_SET(p.pages[g].title, "Team"); page_readdress(&p, g);
    CHECK(override_find(&p, "public/team.html") && !override_find(&p, "public/new-page.html"));      /* the edited file follows */
    override_set(&p, "public/prices.html", "own", 3, false);
    STR_SET(p.pages[g].title, "Prices"); page_readdress(&p, g);
    CHECK(str_eq(p.pages[g].slug, "prices-2") && str_eq(override_find(&p, "public/prices.html")->text, "own"));      /* and never replaces another one */
    STR_SET(p.pages[g].title, "Login"); page_readdress(&p, g);
    CHECK(str_eq(p.pages[g].slug, "login-2"));                    /* no form on it, so /login stays free */
    feature_set(&p, FEAT_AUTH, true);
    CHECK(page_of(&p, "login") > 0 && p.pages[page_of(&p, "login")].feature == FEAT_AUTH && page_of(&p, "signup") > 0);
    project_free(&p);
}
static void commands(void) {
    Project p = {0};
    project_init(&p); project_set_kind(&p, KIND_CLI);
    for (int i = 0; i < 3; i++) { Block *b = block_add(&p, B_COMMAND, 0, -1); STR_SET(b->name, tf("command-%d", command_number(&p))); }
    CHECK(str_eq(p.blocks[2].name, "command-3"));
    block_remove(&p, p.blocks[0].id);
    CHECK(command_number(&p) == 1);
    Block *d = block_duplicate(&p, p.blocks[0].id);
    CHECK(str_eq(d->name, "command-2-2"));
    project_free(&p);
}
static void pictures(const char *dir) {
    Project p = {0};
    const char *err = "", *one = tf("%s/a/Photo 1.png", dir), *two = tf("%s/b/Photo 1.png", dir);
    project_init(&p);
    for (int i = 0; i < 2; i++) {
        Image im = {.w = 2, .h = 2, .px = xcalloc(4, 4)}; Buf f = {0};
        im.px[0] = i ? 0xFFFF0000 : 0xFF00FF00; png_encode(&f, &im); image_free(&im);
        make_dirs(tf("%s/%s", dir, i ? "b" : "a")); CHECK(file_write(i ? two : one, f.p, f.n)); buf_free(&f);
    }
    char a[64], b[64];
    STR_SET(a, asset_add(&p, one, &err)); STR_SET(b, asset_add(&p, two, &err));
    CHECK(str_eq(a, "photo-1.png") && str_eq(b, "photo-1-2.png") && p.nassets == 2);        /* same name, other picture: both stay */
    CHECK(str_eq(asset_add(&p, one, &err), a) && p.nassets == 2);                           /* the same picture again */
    for (int i = 0; i < 3; i++) {                                                           /* drawings in very small and very large units */
        const char *u = (const char *[]){"0.001", "1", "100000000"}[i], *svg = tf("<svg viewBox=\"0 0 %s %s\"><rect width=\"%s\" height=\"%s\"/></svg>", u, u, u, u);
        Image im; int seen = 0;
        CHECK(image_decode((const u8 *)svg, strlen(svg), &im, &err));
        for (int k = 0; k < im.w * im.h; k++) seen += im.px[k] >> 24 == 255;
        CHECK(im.w == 512 && seen > 500 * 500); image_free(&im);
    }
    STR_SET(p.logo, b);
    const char *file = tf("%s/p.ctapj", dir);
    CHECK(project_save(&p, file) && project_load(&p, file, &err));
    CHECK(p.nassets == 1 && asset_find(&p, b));                                             /* unused pictures are not saved */
    project_free(&p);
}
int main(int argc, char **argv) {
    (void)argc;
    if (!assets_init()) return 2;
    ui_load_fonts(); fonts_scan();
    pages(); edited_pages(); commands(); pictures(argv[1]);
    if (bad) printf("designer: %d failed\n", bad); else puts("designer: ok");
    return bad != 0;
}
"""


def main() -> int:
    objects = [str(o) for o in sorted((ROOT / "build" / "obj").glob("*.o")) if o.name != "main.o"]
    if not objects:
        sys.exit("Run ./run.sh --build-only first.")
    with tempfile.TemporaryDirectory(prefix="ctapj-designer-") as tmp:
        Path(tmp, "t.c").write_text(SOURCE)
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-Wall", "-I", str(ROOT / "src"), f"{tmp}/t.c", *objects, "-o", f"{tmp}/t", "-lm", "-ldl"], check=True)
        return subprocess.run([f"{tmp}/t", tmp], env={**os.environ, "HOME": tmp}).returncode


if __name__ == "__main__":
    sys.exit(main())
