/* deflate.c - DEFLATE compressor / decompressor, CRC-32 and the ZIP writer. */
#include "codec.h"
#include <stdlib.h>
#include <time.h>

u32 crc32_of(const void *data, size_t n, u32 crc) {
    static u32 t[256];
    if (!t[1]) for (u32 i = 0; i < 256; i++) { u32 c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; t[i] = c; }
    const u8 *p = data;
    crc = ~crc;
    while (n--) crc = t[(crc ^ *p++) & 255] ^ crc >> 8;
    return ~crc;
}

static const u16 len_base[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const u8  len_bits[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const u16 dist_base[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const u8  dist_bits[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static const u8  clen_order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

/* ---- compressor ------------------------------------------------------------------- */
typedef struct { Buf *out; u32 bits; int n; } BitW;
static void put(BitW *w, u32 v, int n) {
    w->bits |= v << w->n; w->n += n;
    while (w->n >= 8) { buf_putc(w->out, (char)w->bits); w->bits >>= 8; w->n -= 8; }
}
/* Code lengths for the given frequencies, limited to max bits. Builds a plain Huffman
 * tree, then repairs over-long codes so the Kraft sum is exactly one. */
static void code_lengths(const u32 *freq, int n, int max, u8 *len) {
    typedef struct { u32 f; int l, r; } Node;
    Node nd[2 * 288]; int heap[288], hn = 0, nn = n;
    memset(len, 0, (size_t)n);
    for (int i = 0; i < n; i++) { nd[i] = (Node){freq[i], -1, -1}; if (freq[i]) heap[hn++] = i; }
    if (hn == 0) return;
    if (hn == 1) { len[heap[0]] = 1; return; }
    while (hn > 1) {                                       /* n <= 288: a linear scan is plenty fast */
        int pick[2];
        for (int k = 0; k < 2; k++) {
            int b = 0;
            for (int i = 1; i < hn; i++) if (nd[heap[i]].f < nd[heap[b]].f) b = i;
            pick[k] = heap[b]; heap[b] = heap[--hn];
        }
        nd[nn] = (Node){nd[pick[0]].f + nd[pick[1]].f, pick[0], pick[1]};
        heap[hn++] = nn++;
    }
    int stack[600], depth[600], sp = 0, count[33] = {0};
    stack[sp] = nn - 1; depth[sp++] = 0;
    while (sp) {
        int i = stack[--sp], d = depth[sp];
        if (nd[i].l < 0) { len[i] = (u8)MIN(d, max); count[len[i]]++; }
        else { stack[sp] = nd[i].l; depth[sp++] = d + 1; stack[sp] = nd[i].r; depth[sp++] = d + 1; }
    }
    u32 total = 0;
    for (int i = max; i > 0; i--) total += (u32)count[i] << (max - i);
    if (total == 1u << max) return;
    while (total != 1u << max) {
        count[max]--;
        for (int i = max - 1; i > 0; i--) if (count[i]) { count[i]--; count[i + 1] += 2; break; }
        total--;
    }
    int order[288], m = 0;                                  /* hand the lengths back, rarest symbol = longest code */
    for (int i = 0; i < n; i++) if (freq[i]) { int j = m++; while (j > 0 && freq[order[j - 1]] > freq[i]) { order[j] = order[j - 1]; j--; } order[j] = i; }
    int k = 0;
    for (int l = max; l > 0; l--) for (int c = count[l]; c > 0; c--) len[order[k++]] = (u8)l;
}
static void make_codes(const u8 *len, int n, u16 *code) {
    u32 count[16] = {0}, next[16] = {0}, c = 0;
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    for (int b = 1; b < 16; b++) { c = (c + count[b - 1]) << 1; next[b] = c; }
    for (int i = 0; i < n; i++) if (len[i]) {
        u32 v = next[len[i]]++, r = 0;
        for (int b = 0; b < len[i]; b++) { r = r << 1 | (v & 1); v >>= 1; }        /* codes are sent MSB first */
        code[i] = (u16)r;
    }
}
static int len_sym(int l)  { int i = 28; while (len_base[i] > l) i--; return i; }
static int dist_sym(int d) { int i = 29; while (dist_base[i] > d) i--; return i; }

typedef struct { u16 len, dist; } Token;                    /* dist == 0: literal in len */
static void write_block(BitW *w, const Token *t, int n, bool last) {
    u32 lf[288] = {0}, df[30] = {0}, cf[19] = {0};
    for (int i = 0; i < n; i++) if (t[i].dist) { lf[257 + len_sym(t[i].len)]++; df[dist_sym(t[i].dist)]++; } else lf[t[i].len]++;
    lf[256] = 1;
    if (!df[0]) df[0] = 1;
    u8 ll[288], dl[30], cl[19], all[320]; u16 lc[288] = {0}, dc[30] = {0}, cc[19] = {0};
    code_lengths(lf, 286, 15, ll); code_lengths(df, 30, 15, dl);
    int nl = 286, nd = 30;
    while (nl > 257 && !ll[nl - 1]) nl--;
    while (nd > 1 && !dl[nd - 1]) nd--;
    memcpy(all, ll, (size_t)nl); memcpy(all + nl, dl, (size_t)nd);
    struct { u8 s, x; } rl[320]; int rn = 0;                 /* run-length code the code lengths */
    for (int i = 0; i < nl + nd;) {
        int v = all[i], k = 1;
        while (i + k < nl + nd && all[i + k] == v) k++;
        if (!v && k >= 3) { k = MIN(k, 138); rl[rn].s = k < 11 ? 17 : 18; rl[rn++].x = (u8)(k - (k < 11 ? 3 : 11)); i += k; }
        else if (v && k >= 4) { k = MIN(k - 1, 6); rl[rn].s = (u8)v; rl[rn++].x = 0; rl[rn].s = 16; rl[rn++].x = (u8)(k - 3); i += k + 1; }
        else { rl[rn].s = (u8)v; rl[rn++].x = 0; i++; }
    }
    for (int i = 0; i < rn; i++) cf[rl[i].s]++;
    code_lengths(cf, 19, 7, cl);
    make_codes(ll, 286, lc); make_codes(dl, 30, dc); make_codes(cl, 19, cc);
    int nc = 19;
    while (nc > 4 && !cl[clen_order[nc - 1]]) nc--;
    put(w, last, 1); put(w, 2, 2); put(w, (u32)nl - 257, 5); put(w, (u32)nd - 1, 5); put(w, (u32)nc - 4, 4);
    for (int i = 0; i < nc; i++) put(w, cl[clen_order[i]], 3);
    for (int i = 0; i < rn; i++) { put(w, cc[rl[i].s], cl[rl[i].s]); if (rl[i].s >= 16) put(w, rl[i].x, rl[i].s == 16 ? 2 : rl[i].s == 17 ? 3 : 7); }
    for (int i = 0; i < n; i++) {
        if (!t[i].dist) { put(w, lc[t[i].len], ll[t[i].len]); continue; }
        int a = len_sym(t[i].len), b = dist_sym(t[i].dist);
        put(w, lc[257 + a], ll[257 + a]); put(w, (u32)(t[i].len - len_base[a]), len_bits[a]);
        put(w, dc[b], dl[b]); put(w, (u32)(t[i].dist - dist_base[b]), dist_bits[b]);
    }
    put(w, lc[256], ll[256]);
}
static u32 h3(const u8 *p) { return ((u32)p[0] << 16 | (u32)p[1] << 8 | p[2]) * 2654435761u >> 17; }

void deflate(Buf *out, const u8 *in, size_t n) {
    enum { WIN = 32768, MAXTOK = 32768 };
    i32 *head = xmalloc(WIN * sizeof *head), *prev = xmalloc(WIN * sizeof *prev);
    Token *tk = xmalloc(MAXTOK * sizeof *tk);
    int nt = 0;
    BitW w = {.out = out};
    memset(head, 0xFF, WIN * sizeof *head);
    size_t i = 0;
    int plen = 0, pdist = 0; bool pending = false;           /* lazy matching: wait one byte for a longer match */
    while (i < n || pending) {
        int bl = 0, bd = 0;
        if (i + 3 <= n) {
            u32 h = h3(in + i);
            i32 c = head[h];
            int max = (int)MIN(n - i, (size_t)258);
            for (int tries = 96; c >= 0 && (size_t)c + WIN > i && tries--; c = prev[c & (WIN - 1)]) {
                int l = 0;
                if (bl && in[(size_t)c + (size_t)bl] != in[i + (size_t)bl]) continue;
                while (l < max && in[(size_t)c + (size_t)l] == in[i + (size_t)l]) l++;
                if (l > bl) { bl = l; bd = (int)(i - (size_t)c); if (l == max) break; }
            }
            prev[i & (WIN - 1)] = head[h]; head[h] = (i32)i;
        }
        if (bl < 3) bl = 0;
        if (pending) {
            if (plen >= 3 && plen >= bl) {                    /* the previous match wins */
                tk[nt++] = (Token){(u16)plen, (u16)pdist};
                size_t stop = i - 1 + (size_t)plen;
                for (i++; i < stop; i++) if (i + 3 <= n) { u32 h = h3(in + i); prev[i & (WIN - 1)] = head[h]; head[h] = (i32)i; }
                pending = false; plen = 0;
                if (nt >= MAXTOK - 2) { write_block(&w, tk, nt, i >= n); nt = 0; if (i >= n) goto done; }
                continue;
            }
            tk[nt++] = (Token){in[i - 1], 0};
        }
        if (nt >= MAXTOK - 2) { write_block(&w, tk, nt, false); nt = 0; }
        if (i >= n) { pending = false; break; }
        plen = bl; pdist = bd; pending = true; i++;
    }
    write_block(&w, tk, nt, true);
done:
    if (w.n) put(&w, 0, 8 - w.n);
    free(head); free(prev); free(tk);
}

/* ---- decompressor: canonical Huffman, one bit at a time after an 9-bit fast path ------------ */
typedef struct { const u8 *p, *end; u64 bits; int n; bool bad; } BitR;
typedef struct { u16 count[16], sym[288]; u16 fast[512]; } Huff;

static u32 get(BitR *r, int n) {
    while (r->n < n) { if (r->p >= r->end) { r->bad = true; return 0; } r->bits |= (u64)*r->p++ << r->n; r->n += 8; }
    u32 v = (u32)(r->bits & ((1u << n) - 1));
    r->bits >>= n; r->n -= n;
    return v;
}
static void huff_make(Huff *h, const u8 *len, int n) {
    u16 offs[16], code[288];
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0; offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (u16)(offs[i] + h->count[i]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (u16)i;
    make_codes(len, n, code);
    for (int i = 0; i < n; i++) if (len[i] && len[i] <= 9) for (u32 k = code[i]; k < 512; k += 1u << len[i]) h->fast[k] = (u16)(len[i] << 9 | i);
}
static int huff_get(BitR *r, const Huff *h) {
    while (r->n < 15 && r->p < r->end) { r->bits |= (u64)*r->p++ << r->n; r->n += 8; }
    u16 f = h->fast[r->bits & 511];
    if (f) { int l = f >> 9; if (l > r->n) { r->bad = true; return -1; } r->bits >>= l; r->n -= l; return f & 511; }
    int code = 0, first = 0, idx = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)get(r, 1);
        if (r->bad) return -1;
        int c = h->count[l];
        if (code - c < first) return h->sym[idx + code - first];
        idx += c; first = (first + c) << 1; code <<= 1;
    }
    r->bad = true;
    return -1;
}
bool inflate(Buf *out, const u8 *in, size_t n, size_t max) {
    BitR r = {.p = in, .end = in + n};
    size_t start = out->n;
    bool last = false;
    while (!last && !r.bad) {
        last = get(&r, 1);
        u32 type = get(&r, 2);
        if (type == 0) {
            get(&r, r.n & 7);
            u32 len = get(&r, 16); get(&r, 16);
            if (r.bad || out->n - start + len > max) return false;
            while (len && r.n) { buf_putc(out, (char)get(&r, 8)); len--; }
            if ((size_t)(r.end - r.p) < len) return false;
            buf_add(out, r.p, len); r.p += len;
            continue;
        }
        if (type == 3) return false;
        Huff lh, dh;
        u8 len[320] = {0};
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            huff_make(&lh, len, 288); memset(len, 5, 30); huff_make(&dh, len, 30);
        } else {
            int nl = (int)get(&r, 5) + 257, nd = (int)get(&r, 5) + 1, nc = (int)get(&r, 4) + 4;
            for (int i = 0; i < nc; i++) len[clen_order[i]] = (u8)get(&r, 3);
            huff_make(&lh, len, 19);
            memset(len, 0, sizeof len);
            for (int i = 0; i < nl + nd;) {
                int s = huff_get(&r, &lh);
                if (r.bad) return false;
                if (s < 16) { len[i++] = (u8)s; continue; }
                int rep = s == 16 ? 3 + (int)get(&r, 2) : s == 17 ? 3 + (int)get(&r, 3) : 11 + (int)get(&r, 7);
                u8 v = s == 16 && i ? len[i - 1] : 0;
                if (i + rep > nl + nd) return false;
                while (rep--) len[i++] = v;
            }
            u8 dl[32] = {0};
            memcpy(dl, len + nl, (size_t)nd);
            huff_make(&lh, len, nl); huff_make(&dh, dl, nd);
        }
        for (;;) {
            int s = huff_get(&r, &lh);
            if (r.bad) return false;
            if (s == 256) break;
            if (out->n - start >= max) return false;
            if (s < 256) { buf_putc(out, (char)s); continue; }
            s -= 257;
            if (s >= 29) return false;
            u32 l = len_base[s] + get(&r, len_bits[s]);
            int ds = huff_get(&r, &dh);
            if (r.bad || ds >= 30) return false;
            size_t d = dist_base[ds] + get(&r, dist_bits[ds]);
            if (d > out->n - start || out->n - start + l > max) return false;
            buf_reserve(out, l);
            for (char *q = out->p + out->n; l--; q++, out->n++) *q = q[-(ptrdiff_t)d];
        }
    }
    if (out->p) out->p[out->n] = 0;
    return !r.bad;
}

/* ---- ZIP -------------------------------------------------------------------------------------- */
void zip_begin(ZipWriter *z) {
    *z = (ZipWriter){0};
    time_t t = time(NULL);
    struct tm m;
    localtime_r(&t, &m);
    z->dos_time = (u32)(MAX(m.tm_year - 80, 0)) << 25 | (u32)(m.tm_mon + 1) << 21 | (u32)m.tm_mday << 16 | (u32)m.tm_hour << 11 | (u32)m.tm_min << 5 | (u32)m.tm_sec / 2;
}
void zip_add(ZipWriter *z, const char *name, const void *data, size_t n, bool exe) {
    Buf c = {0};
    deflate(&c, data, n);
    bool store = c.n >= n;
    u32 crc = crc32_of(data, n, 0), off = (u32)z->out.n, csize = (u32)(store ? n : c.n), nl = (u32)strlen(name);
    for (int pass = 0; pass < 2; pass++) {                       /* same fields twice: local header, central directory */
        Buf *b = pass ? &z->dir : &z->out;
        buf_u32le(b, pass ? 0x02014b50 : 0x04034b50);
        if (pass) buf_u16le(b, 3 << 8 | 20);                     /* made by Unix, so permissions are honoured */
        buf_u16le(b, 20); buf_u16le(b, 0x0800); buf_u16le(b, store ? 0 : 8); buf_u32le(b, z->dos_time);
        buf_u32le(b, crc); buf_u32le(b, csize); buf_u32le(b, (u32)n); buf_u16le(b, nl); buf_u16le(b, 0);
        if (pass) { buf_u16le(b, 0); buf_u16le(b, 0); buf_u16le(b, 0); buf_u32le(b, (exe ? 0100755u : 0100644u) << 16); buf_u32le(b, off); }
        buf_puts(b, name);
        if (!pass) buf_add(b, store ? data : c.p, csize);
    }
    z->count++;
    buf_free(&c);
}
void zip_end(ZipWriter *z) {
    u32 off = (u32)z->out.n, n = (u32)z->count;
    buf_add(&z->out, z->dir.p, z->dir.n);
    buf_u32le(&z->out, 0x06054b50); buf_u32le(&z->out, 0); buf_u16le(&z->out, n); buf_u16le(&z->out, n);
    buf_u32le(&z->out, (u32)z->dir.n); buf_u32le(&z->out, off); buf_u16le(&z->out, 0);
    buf_free(&z->dir);
}
