/* assets.c - see assets.h. Blob layout: u32 unpacked size, then DEFLATE data that
 * expands to repeated records of { u32 name length, name\0, u32 size, bytes\0 }. */
#include "assets.h"
#include "codec.h"

__asm__(".section .rodata\n.global ctapj_blob\n.balign 16\nctapj_blob:\n.incbin \"" CTAPJ_BLOB "\"\n.global ctapj_blob_end\nctapj_blob_end:\n.byte 0\n.previous\n");
extern const u8 ctapj_blob[], ctapj_blob_end[];

static struct { const char *name; const u8 *data; size_t n; } files[512];
static int nfiles;

static u32 rd(const char *p) { u32 v; memcpy(&v, p, 4); return v; }
bool assets_init(void) {
    static Buf raw;
    size_t total = rd((const char *)ctapj_blob);
    if (!inflate(&raw, ctapj_blob + 4, (size_t)(ctapj_blob_end - ctapj_blob) - 4, total) || raw.n != total) return false;
    for (size_t o = 0; o < raw.n && nfiles < COUNT(files);) {
        u32 nl = rd(raw.p + o);
        files[nfiles].name = raw.p + o + 4; o += 4 + nl + 1;
        files[nfiles].n = rd(raw.p + o); files[nfiles].data = (const u8 *)raw.p + o + 4;
        o += 4 + files[nfiles++].n + 1;
    }
    return true;
}
const u8 *asset_get(const char *name, size_t *n) {
    for (int i = 0; i < nfiles; i++) if (str_eq(files[i].name, name)) { if (n) *n = files[i].n; return files[i].data; }
    return NULL;
}
const char *asset_text(const char *name) { const u8 *d = asset_get(name, NULL); return d ? (const char *)d : ""; }
int asset_count(void) { return nfiles; }
const char *asset_name(int i) { return files[i].name; }
