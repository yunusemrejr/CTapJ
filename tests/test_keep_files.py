#!/usr/bin/env python3
"""The user's work survives: replaced projects, the session, and files on disk.

The functions have no command line, so a small C program is compiled against the
objects of the last build. No window is opened.

    ./run.sh --build-only && tests/test_keep_files.py
"""
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = r"""
#include "app.h"
#include "assets.h"
#include "codec.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
static int bad;
#define CHECK(x) do { if (!(x)) { printf("    FAIL line %d: %s\n", __LINE__, #x); bad++; } } while (0)

static void files(const char *dir) {
    const char *real = tf("%s/real.txt", dir), *link = tf("%s/link.txt", dir), *fresh = tf("%s/fresh.txt", dir);
    struct stat st;
    CHECK(file_write(real, "one", 3) && chmod(real, 0640) == 0 && symlink("real.txt", link) == 0);
    CHECK(file_write(link, "two", 3));
    CHECK(lstat(link, &st) == 0 && S_ISLNK(st.st_mode));                         /* the link is still a link */
    Buf b = {0};
    CHECK(file_read(real, &b) && b.n == 3 && !memcmp(b.p, "two", 3)); buf_free(&b);
    CHECK(stat(real, &st) == 0 && (st.st_mode & 0777) == 0640);                 /* and the file as private as before */
    CHECK(file_write(fresh, "", 0) && file_exists(fresh));
    CHECK(!file_write(tf("%s/no/such/folder/x", dir), "x", 1));
}
static const char *picture(const char *dir) {
    Image im = {.w = 2, .h = 2, .px = xcalloc(4, 4)}; Buf f = {0};
    png_encode(&f, &im); image_free(&im);
    const char *path = tf("%s/own.png", dir);
    file_write(path, f.p, f.n); buf_free(&f);
    return path;
}
static void projects(const char *dir) {
    const char *first = tf("%s/first.ctapj", dir), *second = tf("%s/second.ctapj", dir);
    Project p = {0};
    project_example(&p, 3); STR_SET(p.name, "Second"); override_set(&p, "b.txt", "b", 1, false);
    CHECK(project_save(&p, second)); project_free(&p);

    app_init(NULL);                                                              /* a project with a picture, an edited file and a file name */
    dialog_result(DLG_SAVE, first);
    CHECK(str_eq(A.path, first) && !A.dirty);
    app_picture(picture(dir));
    CHECK(A.dirty);                                                              /* pictures are not in the undo history, yet they are a change */
    STR_SET(A.p.name, "First"); override_set(&A.p, "a.txt", "a", 1, false);

    dialog_result(DLG_OPEN, second);
    CHECK(str_eq(A.p.name, "Second") && str_eq(A.path, second) && !A.dirty && override_find(&A.p, "b.txt") && !override_find(&A.p, "a.txt"));
    A.step = STEP_DESIGN; app_undo(false);
    CHECK(str_eq(A.p.name, "First") && str_eq(A.path, first) && A.dirty);        /* its own file name: saving must not hit second.ctapj */
    CHECK(override_find(&A.p, "a.txt") && !override_find(&A.p, "b.txt") && asset_find(&A.p, A.p.logo));
    app_undo(true);
    CHECK(str_eq(A.p.name, "Second") && str_eq(A.path, second) && override_find(&A.p, "b.txt") && !asset_find(&A.p, "own.png"));
    app_undo(false);
    CHECK(str_eq(A.p.name, "First") && asset_find(&A.p, "own.png"));

    Project q = {0};                                                             /* the same for examples and empty projects */
    project_example(&q, 5); app_take(&q, "");
    CHECK(!A.path[0] && A.dirty && !A.p.nover && !A.p.nassets);
    for (int i = 0; i < 150; i++) { q = (Project){0}; project_example(&q, i % 7); app_take(&q, ""); }      /* more than the history holds */
    for (int i = 0; i < 150; i++) app_undo(false);
    dialog_result(DLG_OPEN, tf("%s/missing.ctapj", dir));                        /* failing to open changes nothing */
    CHECK(!A.path[0] && A.p.npages > 0);

    dialog_result(DLG_OPEN, second);                                             /* undoing a new page title takes the edited page along */
    int g = page_add(&A.p, "New page", -1); override_set(&A.p, "public/new-page.html", "mine", 4, false); history_reset();
    STR_SET(A.p.pages[g].title, "Team"); page_readdress(&A.p, g);
    Project same = {0}; project_example(&same, 1); app_take(&same, "");          /* records the title as a step, then goes on */
    app_undo(false); CHECK(override_find(&A.p, "public/team.html"));
    app_undo(false); CHECK(override_find(&A.p, "public/new-page.html") && !override_find(&A.p, "public/team.html"));
    app_undo(true); CHECK(override_find(&A.p, "public/team.html"));

    Project web = {0}; project_init(&web);                                       /* another kind puts the same pages in another order */
    feature_set(&web, FEAT_SERVICES, true); feature_set(&web, FEAT_ABOUT, true);
    override_set(&web, "public/services.html", "mine", 4, false); app_take(&web, "");
    project_set_kind(&A.p, KIND_MULTI); same = (Project){0}; project_example(&same, 1); app_take(&same, "");
    app_undo(false); CHECK(A.p.kind == KIND_MULTI && override_find(&A.p, "public/services.html"));
    app_undo(false); CHECK(A.p.kind == KIND_WEB && override_find(&A.p, "public/services.html") && !override_find(&A.p, "public/about.html"));

    char here[1024]; CHECK(getcwd(here, sizeof here) && chdir(dir) == 0);        /* a relative name on the command line */
    dialog_result(DLG_OPEN, "first.ctapj");
    CHECK(A.path[0] == '/' && str_ends(A.path, "/first.ctapj") && chdir(here) == 0);
    dialog_result(DLG_OPEN, second);
    app_shutdown();                                                              /* the session knows its file */
    A = (App){0};
    app_init(NULL);
    CHECK(str_eq(A.p.name, "Second") && str_eq(A.path, second) && !A.dirty);
    app_changed(); app_shutdown(); A = (App){0}; app_init(NULL);
    CHECK(str_eq(A.path, second) && A.dirty);
    app_shutdown(); unlink(second); A = (App){0}; app_init(NULL);
    CHECK(str_eq(A.p.name, "Second") && !A.path[0]);                             /* unless that file is gone */
    app_shutdown();
}
int main(int argc, char **argv) {
    (void)argc;
    if (!assets_init()) return 2;
    ui_load_fonts(); fonts_scan();
    files(argv[1]); projects(argv[1]);
    if (bad) printf("keep files: %d failed\n", bad); else puts("keep files: ok");
    return bad != 0;
}
"""


def main() -> int:
    objects = [str(o) for o in sorted((ROOT / "build" / "obj").glob("*.o")) if o.name != "main.o"]
    if not objects:
        sys.exit("Run ./run.sh --build-only first.")
    with tempfile.TemporaryDirectory(prefix="ctapj-keep-") as tmp:
        Path(tmp, "t.c").write_text(SOURCE)
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu17", "-Wall", "-I", str(ROOT / "src"), *os.environ.get("CFLAGS", "").split(), f"{tmp}/t.c", *objects, "-o", f"{tmp}/t", "-lm", "-ldl"], check=True)
        return subprocess.run([f"{tmp}/t", tmp], env={**os.environ, "HOME": tmp, "XDG_DATA_HOME": f"{tmp}/data"}).returncode


if __name__ == "__main__":
    sys.exit(main())
