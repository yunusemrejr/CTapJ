/* pack.c - build-time tool: packs directories into the asset blob (see src/assets.h).
 *     pack OUTPUT DIR...        names inside the blob are relative to each DIR's parent,
 * except that "assets/" is dropped: assets/fonts/x.ttf becomes fonts/x.ttf. */
#include "../src/codec.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>

Color named_color(const char *n, bool *ok) { (void)n; *ok = false; return 0; }      /* image.c hook, unused here */

static Buf raw;
static int count;
static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static void walk(const char *dir, const char *prefix) {
    DIR *d = opendir(dir);
    if (!d) { fprintf(stderr, "pack: cannot open %s\n", dir); exit(1); }
    char *names[512]; int n = 0;
    for (struct dirent *e; (e = readdir(d)) && n < COUNT(names);) if (e->d_name[0] != '.') names[n++] = xstrdup(e->d_name);
    closedir(d);
    qsort(names, (size_t)n, sizeof *names, by_name);         /* same input, same binary */
    for (int i = 0; i < n; i++) {
        char *path = xstrdup(tf("%s/%s", dir, names[i])), *name = xstrdup(tf("%s%s", prefix, names[i]));
        if (dir_exists(path)) { char *p = xstrdup(tf("%s/", name)); walk(path, p); free(p); }
        else {
            Buf f = {0};
            if (!file_read(path, &f)) { fprintf(stderr, "pack: cannot read %s\n", path); exit(1); }
            buf_u32le(&raw, (u32)strlen(name)); buf_add(&raw, name, strlen(name) + 1);
            buf_u32le(&raw, (u32)f.n); buf_add(&raw, f.p, f.n); buf_putc(&raw, 0);
            buf_free(&f); count++;
        }
        free(path); free(name); free(names[i]);
    }
}
int main(int argc, char **argv) {
    if (argc < 3) { fputs("usage: pack OUTPUT DIR...\n", stderr); return 2; }
    for (int i = 2; i < argc; i++) { const char *b = path_base(argv[i]); walk(argv[i], str_eq(b, "assets") ? "" : tf("%s/", b)); }
    Buf out = {0};
    buf_u32le(&out, (u32)raw.n);
    deflate(&out, (const u8 *)raw.p, raw.n);
    if (!file_write(argv[1], out.p, out.n)) { fprintf(stderr, "pack: cannot write %s\n", argv[1]); return 1; }
    printf("packed %d files, %zu KB -> %zu KB\n", count, raw.n / 1024, out.n / 1024);
    return 0;
}
