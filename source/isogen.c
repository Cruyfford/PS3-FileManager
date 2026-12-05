/* ISO9660 image from a folder tree - used for PS2 DVDs the console won't read sector by sector
 * (it mounts them as ISO9660 at /dev_ps2disc instead). Plain ISO9660, PS2-style names (FILE.EXT;1),
 * directories first, then file data in directory order. */
#include "isogen.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <malloc.h>

#define SEC 2048
#define MAXN 8192
#define BUFSZ (1024 * 1024)

typedef struct {
    char name[128];      /* as stored on disc (files get ";1") */
    char path[1024];     /* source path */
    int dir, parent, first, count;   /* children: nodes[first .. first+count) */
    uint64_t size;
    uint32_t lba, dsize; /* extent + directory size (bytes) */
    int pt_no;           /* path table number (dirs) */
} node_t;

static node_t *nd;
static int nn;

static void up(char *s) { for (; *s; s++) *s = toupper((unsigned char)*s); }

static int cmp_name(const void *a, const void *b)
{
    return strcmp(((const node_t *)a)->name, ((const node_t *)b)->name);
}

/* breadth-first scan so each directory's children are contiguous */
static int scan(const char *root, char *err, int en)
{
    vfs_entry_t *ents = malloc(sizeof(vfs_entry_t) * 2048);
    if (!ents) return -1;
    nn = 1;
    memset(&nd[0], 0, sizeof(node_t));
    nd[0].dir = 1; nd[0].parent = 0;
    snprintf(nd[0].path, sizeof(nd[0].path), "%s", root);
    for (int i = 0; i < nn; i++) {
        if (!nd[i].dir) continue;
        int c = vfs_list(nd[i].path, ents, 2048);
        if (c < 0) { snprintf(err, en, "can't list %s", nd[i].path); free(ents); return -1; }
        nd[i].first = nn; nd[i].count = 0;
        for (int k = 0; k < c; k++) {
            if (!strcmp(ents[k].name, ".") || !strcmp(ents[k].name, "..")) continue;
            if (nn >= MAXN) { snprintf(err, en, "too many files"); free(ents); return -1; }
            node_t *x = &nd[nn++];
            memset(x, 0, sizeof(*x));
            x->dir = ents[k].is_dir; x->size = ents[k].size; x->parent = i;
            snprintf(x->name, sizeof(x->name), "%s", ents[k].name);
            up(x->name);
            if (!x->dir && !strchr(x->name, ';')) strncat(x->name, ";1", sizeof(x->name) - strlen(x->name) - 1);
            snprintf(x->path, sizeof(x->path), "%s/%s", nd[i].path, ents[k].name);
            nd[i].count++;
        }
        qsort(&nd[nd[i].first], nd[i].count, sizeof(node_t), cmp_name);
        /* children of already-sorted siblings keep their parent index valid: fix parents after sort */
        for (int k = nd[i].first; k < nd[i].first + nd[i].count; k++) nd[k].parent = i;
    }
    free(ents);
    return 0;
}

static int rec_len(const char *name) { int l = 33 + (int)strlen(name); return l + (l & 1); }

static void both16(uint8_t *p, uint16_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 8; p[3] = v; }
static void both32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; p[4] = v >> 24; p[5] = v >> 16; p[6] = v >> 8; p[7] = v; }

static void dir_size(int i)
{
    /* "." and ".." + children, records never cross a sector */
    uint32_t off = 34 + 34, secs = 1;
    for (int k = nd[i].first; k < nd[i].first + nd[i].count; k++) {
        int l = rec_len(nd[k].name);
        if (off % SEC + l > SEC) { off += SEC - off % SEC; }
        off += l;
    }
    secs = (off + SEC - 1) / SEC;
    nd[i].dsize = secs * SEC;
}

static int put_rec(uint8_t *b, const node_t *x, const char *nm, int nl)
{
    int l = 33 + nl; l += l & 1;
    memset(b, 0, l);
    b[0] = l;
    both32(b + 2, x->lba);
    both32(b + 10, x->dir ? x->dsize : (uint32_t)x->size);
    b[18] = 100; b[19] = 1; b[20] = 1; b[24] = 0;   /* 2000-01-01 */
    b[25] = x->dir ? 2 : 0;
    both16(b + 28, 1);
    b[32] = nl;
    memcpy(b + 33, nm, nl);
    return l;
}

static void dec_str(uint8_t *p, int n, const char *s) { memset(p, ' ', n); int l = (int)strlen(s); memcpy(p, s, l < n ? l : n); }

int isogen_build(const char *root, const char *volid, isogen_write_fn wr, void *ctx,
                 volatile int *cancel, void (*prog)(uint64_t), uint64_t *total, char *err, int en)
{
    nd = calloc(MAXN, sizeof(node_t));
    uint8_t *buf = memalign(128, BUFSZ);   /* /dev_bdvd reads need an aligned buffer */
    int rc = -1;
    if (!nd || !buf) { snprintf(err, en, "out of memory"); goto out; }
    if (scan(root, err, en)) goto out;

    /* path table: directories in breadth-first order (already the node order) */
    int ndir = 0; uint32_t pt_size = 0;
    for (int i = 0; i < nn; i++) if (nd[i].dir) {
        nd[i].pt_no = ++ndir;
        int l = i == 0 ? 1 : (int)strlen(nd[i].name);
        pt_size += 8 + l + (l & 1);
        dir_size(i);
    }
    uint32_t pt_secs = (pt_size + SEC - 1) / SEC;
    uint32_t lba = 18;
    uint32_t pt_l = lba; lba += pt_secs;
    uint32_t pt_m = lba; lba += pt_secs;
    for (int i = 0; i < nn; i++) if (nd[i].dir) { nd[i].lba = lba; lba += nd[i].dsize / SEC; }
    for (int i = 0; i < nn; i++) if (!nd[i].dir) { nd[i].lba = nd[i].size ? lba : 0; lba += (uint32_t)((nd[i].size + SEC - 1) / SEC); }
    uint32_t vol_secs = lba;
    if (total) *total = (uint64_t)vol_secs * SEC;

    /* system area + PVD + terminator */
    memset(buf, 0, 18 * SEC);
    uint8_t *p = buf + 16 * SEC;
    p[0] = 1; memcpy(p + 1, "CD001", 5); p[6] = 1;
    dec_str(p + 8, 32, "PLAYSTATION");
    char vid[33]; snprintf(vid, sizeof(vid), "%s", volid ? volid : "PS2DISC"); up(vid);
    dec_str(p + 40, 32, vid);
    both32(p + 80, vol_secs);
    both16(p + 120, 1); both16(p + 124, 1); both16(p + 128, SEC);
    both32(p + 132, pt_size);
    p[140] = pt_l; p[141] = pt_l >> 8; p[142] = pt_l >> 16; p[143] = pt_l >> 24;
    p[148] = pt_m >> 24; p[149] = pt_m >> 16; p[150] = pt_m >> 8; p[151] = pt_m;
    { uint8_t z = 0; put_rec(p + 156, &nd[0], (char *)&z, 1); }
    dec_str(p + 190, 128, ""); dec_str(p + 318, 128, ""); dec_str(p + 446, 128, ""); dec_str(p + 574, 128, "");
    dec_str(p + 702, 37, ""); dec_str(p + 739, 37, ""); dec_str(p + 776, 37, "");
    for (int k = 0; k < 4; k++) { memcpy(p + 813 + 17 * k, "0000000000000000", 16); p[813 + 17 * k + 16] = 0; }
    p[881] = 1;
    p = buf + 17 * SEC; p[0] = 255; memcpy(p + 1, "CD001", 5); p[6] = 1;
    if (wr(ctx, buf, 18 * SEC)) { snprintf(err, en, "write failed"); goto out; }
    if (prog) prog(18 * SEC);

    /* path tables (L then M) */
    for (int m = 0; m < 2; m++) {
        memset(buf, 0, pt_secs * SEC);
        uint32_t o = 0;
        for (int i = 0; i < nn; i++) if (nd[i].dir) {
            const char *nm = i == 0 ? "\0" : nd[i].name;
            int l = i == 0 ? 1 : (int)strlen(nm);
            uint8_t *e = buf + o;
            e[0] = l;
            uint32_t x = nd[i].lba; uint16_t par = nd[nd[i].parent].pt_no;
            if (!m) { e[2] = x; e[3] = x >> 8; e[4] = x >> 16; e[5] = x >> 24; e[6] = par; e[7] = par >> 8; }
            else { e[2] = x >> 24; e[3] = x >> 16; e[4] = x >> 8; e[5] = x; e[6] = par >> 8; e[7] = par; }
            memcpy(e + 8, nm, l);
            o += 8 + l + (l & 1);
        }
        if (wr(ctx, buf, pt_secs * SEC)) { snprintf(err, en, "write failed"); goto out; }
        if (prog) prog(pt_secs * SEC);
    }

    /* directory extents */
    for (int i = 0; i < nn; i++) if (nd[i].dir) {
        uint8_t *d = calloc(1, nd[i].dsize);
        if (!d) { snprintf(err, en, "out of memory"); goto out; }
        uint32_t o = 0;
        uint8_t z0 = 0, z1 = 1;
        o += put_rec(d + o, &nd[i], (char *)&z0, 1);
        o += put_rec(d + o, &nd[nd[i].parent], (char *)&z1, 1);
        for (int k = nd[i].first; k < nd[i].first + nd[i].count; k++) {
            int l = rec_len(nd[k].name);
            if (o % SEC + l > SEC) o += SEC - o % SEC;
            put_rec(d + o, &nd[k], nd[k].name, (int)strlen(nd[k].name));
            o += l;
        }
        int w = wr(ctx, d, nd[i].dsize);
        free(d);
        if (w) { snprintf(err, en, "write failed"); goto out; }
        if (prog) prog(nd[i].dsize);
    }

    /* file data. A file that can't be fully read is zero-filled to its declared size so the
       ISO layout stays correct; such files are counted and named in the error string. */
    int bad = 0; char bad_name[128] = "";
    for (int i = 0; i < nn; i++) {
        if (nd[i].dir || !nd[i].size) continue;
        if (cancel && *cancel) { snprintf(err, en, "cancelled"); goto out; }
        vfs_file_t *f = vfs_open_read(nd[i].path);
        int readfail = (f == NULL);
        uint64_t left = nd[i].size;
        while (left) {
            if (cancel && *cancel) { if (f) vfs_close(f); snprintf(err, en, "cancelled"); goto out; }
            uint32_t want = left > BUFSZ ? BUFSZ : (uint32_t)left;
            uint32_t got = 0;
            if (f && !readfail) {
                while (got < want) {
                    int64_t r = vfs_read(f, buf + got, want - got);
                    if (r <= 0) break;
                    got += (uint32_t)r;
                }
                if (got < want) readfail = 1;
            }
            if (got < want) memset(buf + got, 0, want - got);   /* zero-fill the unreadable tail */
            uint32_t padded = want;
            if (left == want && want % SEC) { padded = (want + SEC - 1) / SEC * SEC; memset(buf + want, 0, padded - want); }
            if (wr(ctx, buf, padded)) { if (f) vfs_close(f); snprintf(err, en, "write failed"); goto out; }
            if (prog) prog(padded);
            left -= want;
        }
        if (f) vfs_close(f);
        if (readfail) { if (!bad) snprintf(bad_name, sizeof(bad_name), "%s", nd[i].name); bad++; }
    }
    if (bad) snprintf(err, en, "%d file(s) unreadable, zero-filled (e.g. %s)", bad, bad_name);
    rc = bad ? 1 : 0;      /* 1 = finished with warnings (ISO is complete) */
out:
    free(nd); nd = NULL;
    free(buf);
    return rc;
}
