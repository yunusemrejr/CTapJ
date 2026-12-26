/* ============================================================================
 * gen.h - turns a Project into files, and files into a ZIP.
 *
 * gen_build() fills a value tree from the project, then walks templates/manifest,
 * which lists output path, template and condition for every file. Hand-edited
 * files replace their generated version; new files are added.
 * ========================================================================== */
#ifndef CTAPJ_GEN_H
#define CTAPJ_GEN_H
#include "model.h"

typedef struct { char *path; Buf data; bool exec, binary, edited; } GenFile;
typedef struct { GenFile *f; int n, cap; } FileSet;

void gen_build(Project *p, FileSet *out);         /* replaces the previous contents */
void gen_free(FileSet *s);
int  gen_find(const FileSet *s, const char *path);
void gen_zip(const Project *p, const FileSet *s, Buf *out);
bool gen_write_dir(const FileSet *s, const char *dir);   /* unpacked, for testing */
Image gen_logo(Project *p, int size);             /* the uploaded logo, or initials on the brand colour */
Color brand_surface(const Project *p);
Color brand_line(const Project *p);
Color brand_muted(const Project *p);
#endif
