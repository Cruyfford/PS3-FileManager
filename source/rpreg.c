/* Remote Play registration in xRegistry.sys - C port of tools/ps3rp.py (PS3 Hub repo). */
#include "rpreg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef RP_HOST_TEST
#include "vfs.h"
#include <polarssl/sha1.h>
#endif

static const uint8_t TERM[5] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE };

typedef struct { uint32_t off; const char *name; uint16_t len; } rkey_t;
typedef struct { uint16_t flags, koff, unk; uint8_t typ, term; uint16_t len; const uint8_t *d; } rval_t;
typedef struct {
    const uint8_t *b; size_t n;
    rkey_t *keys; int nk;
    rval_t *vals; int nv;
    size_t vstart, vend;
} xreg_t;

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put16(uint8_t *p, uint16_t v) { p[0] = v >> 8; p[1] = (uint8_t)v; }

static void xr_free(xreg_t *x) { free(x->keys); free(x->vals); memset(x, 0, sizeof(*x)); }

#define FAIL(...) do { if (err) snprintf(err, errn, __VA_ARGS__); xr_free(x); return -1; } while (0)

static int xr_parse(xreg_t *x, const uint8_t *b, size_t n, char *err, int errn)
{
    memset(x, 0, sizeof(*x)); x->b = b; x->n = n;
    if (n < 0x10010 || memcmp(b, "\xBC\xAD\xAD\xBC", 4)) FAIL("not an xRegistry.sys file");
    int cap = 1024; x->keys = malloc(cap * sizeof(rkey_t));
    size_t p = 0x10;
    while (1) {
        if (p + 6 > n) FAIL("key table: no terminator");
        if (!memcmp(b + p, TERM, 5)) break;
        uint16_t ln = be16(b + p + 2);
        if (p + 6 + ln > n || b[p + 5] != '/' || b[p + 5 + ln] != 0) FAIL("key table: bad entry at 0x%X", (unsigned)p);
        if (x->nk == cap) { cap *= 2; x->keys = realloc(x->keys, cap * sizeof(rkey_t)); }
        x->keys[x->nk++] = (rkey_t){ (uint32_t)(p - 0x10), (const char *)b + p + 5, ln };
        p += 6 + ln;
    }
    if (be16(b + 0xFFF0) == 0x4D26) x->vstart = 0xFFF2;
    else {
        size_t i;
        for (i = p; i + 3 <= n; i++) if (b[i] == 0x4D && b[i + 1] == 0x26 && b[i + 2] == 0) break;
        if (i + 3 > n) FAIL("value table not found");
        x->vstart = i + 2;
    }
    cap = 2048; x->vals = malloc(cap * sizeof(rval_t));
    p = x->vstart;
    while (1) {
        if (p + 5 > n) FAIL("value table: no terminator");
        if (!memcmp(b + p, TERM, 5)) break;
        if (p + 10 > n) FAIL("value table: no terminator");
        rval_t v = { be16(b + p), be16(b + p + 2), be16(b + p + 4), b[p + 8], 0, be16(b + p + 6), b + p + 9 };
        if (p + 10 + v.len > n) FAIL("value table: bad entry at 0x%X (flags %04X len %u)", (unsigned)p, v.flags, v.len);
        v.term = b[p + 9 + v.len];               /* usually 0, but not always: kept as found */
        /* flags 0x7A marks a deleted/free entry; live entries (usually 0x0000) point at a key.
           Entries whose key can't be found are kept as they are and never touched. */
        if (x->nv == cap) { cap *= 2; x->vals = realloc(x->vals, cap * sizeof(rval_t)); }
        x->vals[x->nv++] = v;
        p += 10 + v.len;
    }
    x->vend = p;
    return 0;
}

static const char *key_name(const xreg_t *x, uint16_t off, uint16_t *len)
{
    for (int k = 0; k < x->nk; k++) if (x->keys[k].off == off) { *len = x->keys[k].len; return x->keys[k].name; }
    return NULL;
}

static rval_t *xr_find(xreg_t *x, const char *name)
{
    size_t nl = strlen(name);
    for (int i = 0; i < x->nv; i++) {
        if (x->vals[i].flags == 0x7A) continue;   /* deleted entry */
        uint16_t l; const char *k = key_name(x, x->vals[i].koff, &l);
        if (k && l == nl && !memcmp(k, name, nl)) return &x->vals[i];
    }
    return NULL;
}

/* serialize: same length as the input, value table rebuilt in place */
static uint8_t *xr_dump(const xreg_t *x, char *err, int errn)
{
    size_t body = 5;
    for (int i = 0; i < x->nv; i++) body += 10 + x->vals[i].len;
    size_t room = x->n - x->vstart;
    if (body > room) { if (err) snprintf(err, errn, "no room left in the registry"); return NULL; }
    uint8_t fill = x->vend + 5 < x->n ? x->b[x->vend + 5] : 0;
    uint8_t *o = malloc(x->n);
    if (!o) return NULL;
    memcpy(o, x->b, x->vstart);
    size_t p = x->vstart;
    for (int i = 0; i < x->nv; i++) {
        const rval_t *v = &x->vals[i];
        put16(o + p, v->flags); put16(o + p + 2, v->koff); put16(o + p + 4, v->unk); put16(o + p + 6, v->len);
        o[p + 8] = v->typ; memcpy(o + p + 9, v->d, v->len); o[p + 9 + v->len] = v->term;
        p += 10 + v->len;
    }
    memcpy(o + p, TERM, 5); p += 5;
    memset(o + p, fill, x->n - p);
    return o;
}

static void hex(char *o, const uint8_t *d, int n) { static const char h[] = "0123456789abcdef"; for (int i = 0; i < n; i++) { o[2 * i] = h[d[i] >> 4]; o[2 * i + 1] = h[d[i] & 15]; } o[2 * n] = 0; }

typedef struct { rval_t *nick, *mac, *id, *ktype, *key; } slot_t;

static int get_slot(xreg_t *x, int n, slot_t *s)
{
    char b[64];
    #define F(field, nm) snprintf(b, sizeof(b), "/setting/premo/psp%02d/" nm, n); s->field = xr_find(x, b);
    F(nick, "nickname") F(mac, "macAddress") F(id, "id") F(ktype, "keyType") F(key, "key")
    #undef F
    return s->nick && s->mac && s->id && s->ktype && s->key;
}

static void slot_entry(const slot_t *s, int n, rp_entry_t *e)
{
    memset(e, 0, sizeof(*e)); e->slot = n;
    int l = 0; while (l < s->nick->len && l < 63 && s->nick->d[l]) l++;
    memcpy(e->nick, s->nick->d, l);
    hex(e->mac, s->mac->d, s->mac->len > 6 ? 6 : s->mac->len);
    hex(e->id, s->id->d, s->id->len > 16 ? 16 : s->id->len);
    hex(e->key, s->key->d, s->key->len > 16 ? 16 : s->key->len);
}

static int slot_used(const slot_t *s)
{
    for (int i = 0; i < s->id->len; i++) if (s->id->d[i]) return 1;
    for (int i = 0; i < s->key->len; i++) if (s->key->d[i]) return 1;
    return 0;
}

int rp_parse_buf(const uint8_t *buf, size_t len, rp_entry_t *out, int max, char *err, int errn)
{
    xreg_t x;
    if (xr_parse(&x, buf, len, err, errn)) return -1;
    int c = 0, any = 0;
    for (int n = 1; n <= 8; n++) {
        slot_t s;
        if (!get_slot(&x, n, &s)) continue;
        any = 1;
        if (slot_used(&s) && c < max) slot_entry(&s, n, &out[c++]);
    }
    xr_free(&x);
    if (!any) { if (err) snprintf(err, errn, "no Remote Play slots in this registry"); return -1; }
    return c;
}

int rp_register_buf(const uint8_t *buf, size_t len, const char *nick, const uint8_t rnd[38],
                    uint8_t **outbuf, rp_entry_t *ent, char *err, int errn)
{
    xreg_t xs, *x = &xs;
    *outbuf = NULL;
    if (xr_parse(x, buf, len, err, errn)) return -1;
    /* the parse must reproduce the original bytes exactly before anything is changed */
    uint8_t *same = xr_dump(x, err, errn);
    if (!same || memcmp(same, buf, len)) { free(same); FAIL("registry round-trip check failed"); }
    free(same);
    int n = 0; slot_t s;
    for (int i = 1; i <= 8 && !n; i++) if (get_slot(x, i, &s) && !slot_used(&s)) n = i;
    if (!n) FAIL("all 8 Remote Play slots are in use");
    get_slot(x, n, &s);
    /* an unused slot on a real console has empty (0-byte) fields; a used one has 6 / 16 / 16 */
    if ((s.mac->len && s.mac->len != 6) || (s.id->len && s.id->len != 16) || (s.key->len && s.key->len != 16))
        FAIL("psp%02d sizes: nick %u/t%u  mac %u/t%u  id %u/t%u  keyType %u/t%u  key %u/t%u - nothing changed", n,
             s.nick->len, s.nick->typ, s.mac->len, s.mac->typ, s.id->len, s.id->typ, s.ktype->len, s.ktype->typ, s.key->len, s.key->typ);

    uint8_t mac[6], id[16], key[16];
    memcpy(mac, rnd, 6); memcpy(id, rnd + 6, 16); memcpy(key, rnd + 22, 16);
    mac[0] = (mac[0] & 0xFC) | 0x02;              /* locally administered, unicast */

    /* nickname: keep a fixed-size field if the registry uses one */
    uint8_t nk[64]; size_t nl = strlen(nick); if (nl > 32) nl = 32;
    size_t old = s.nick->len, total;
    memset(nk, 0, sizeof(nk)); memcpy(nk, nick, nl);
    if (old > nl + 1) total = old;
    else if (!old || s.nick->d[old - 1] == 0) total = nl + 1;
    else total = nl;
    if (total > sizeof(nk)) total = sizeof(nk);

    s.nick->d = nk; s.nick->len = (uint16_t)total;
    s.mac->d = mac; s.id->d = id; s.key->d = key;
    s.mac->len = 6; s.id->len = 16; s.key->len = 16;
    uint8_t *o = xr_dump(x, err, errn);
    if (!o) { xr_free(x); return -1; }

    rp_entry_t chk[8];
    char e2[128];
    int c = rp_parse_buf(o, len, chk, 8, e2, sizeof(e2));
    int found = 0;
    for (int i = 0; i < c; i++) if (chk[i].slot == n) { found = 1; *ent = chk[i]; }
    if (c < 0 || !found) { free(o); FAIL("verification of the new registry failed"); }
    xr_free(x);
    *outbuf = o;
    return 0;
}

/* text listing of every live entry whose key contains "premo" or "remote" (diagnostics) */
int rp_dump_buf(const uint8_t *buf, size_t len, char *out, int n)
{
    xreg_t xs, *x = &xs;
    char err[160];
    if (xr_parse(x, buf, len, err, sizeof(err))) return snprintf(out, n, "parse error: %s\n", err);
    int o = snprintf(out, n, "xRegistry: %d keys, %d values, values 0x%X-0x%X\n", x->nk, x->nv, (unsigned)x->vstart, (unsigned)x->vend);
    for (int i = 0; i < x->nv && o < n - 200; i++) {
        const rval_t *v = &x->vals[i];
        uint16_t l; const char *k = key_name(x, v->koff, &l);
        if (!k) continue;
        char name[160]; int nl = l < 159 ? l : 159; memcpy(name, k, nl); name[nl] = 0;
        if (!strstr(name, "premo") && !strstr(name, "emote")) continue;
        o += snprintf(out + o, n - o, "%s%s t%u len%u term%02X: ", v->flags == 0x7A ? "[deleted] " : "", name, v->typ, v->len, v->term);
        for (int j = 0; j < v->len && j < 40 && o < n - 4; j++) o += snprintf(out + o, n - o, "%02x", v->d[j]);
        if (v->typ == 2 && v->len) {
            o += snprintf(out + o, n - o, " \"");
            for (int j = 0; j < v->len && j < 40 && o < n - 4; j++) out[o++] = (v->d[j] >= 32 && v->d[j] < 127) ? v->d[j] : '.';
            o += snprintf(out + o, n - o, "\"");
        }
        o += snprintf(out + o, n - o, "\n");
    }
    o += snprintf(out + o, n - o, "--- all keys with premo/remote:\n");
    for (int k = 0; k < x->nk && o < n - 200; k++) {
        char name[160]; int nl = x->keys[k].len < 159 ? x->keys[k].len : 159;
        memcpy(name, x->keys[k].name, nl); name[nl] = 0;
        if (strstr(name, "premo") || strstr(name, "emote")) o += snprintf(out + o, n - o, "%04X %s\n", x->keys[k].off, name);
    }
    xr_free(x);
    return o;
}

int rp_json(const rp_entry_t *e, char *out, int n)
{
    char nk[128]; int j = 0;
    for (const char *p = e->nick; *p && j < 120; p++) { if (*p == '"' || *p == '\\') nk[j++] = '\\'; nk[j++] = *p; }
    nk[j] = 0;
    return snprintf(out, n, "{\n \"nickname\": \"%s\",\n \"psp_mac\": \"%s\",\n \"psp_id\": \"%s\",\n \"pkey\": \"%s\"\n}\n", nk, e->mac, e->id, e->key);
}

#ifndef RP_HOST_TEST
/* ------------------------------------------------------------------ console side */
static int read_all(const char *path, uint8_t **buf, size_t *len)
{
    vfs_file_t *f = vfs_open_read(path);
    if (!f) return -1;
    uint64_t sz = vfs_size(f);
    if (sz < 0x10010 || sz > 4 * 1024 * 1024) { vfs_close(f); return -1; }
    uint8_t *b = malloc(sz);
    if (!b || vfs_read(f, b, (uint32_t)sz) != (int64_t)sz) { free(b); vfs_close(f); return -1; }
    vfs_close(f);
    *buf = b; *len = sz;
    return 0;
}

static int write_all(const char *path, const uint8_t *b, size_t len, int in_place)
{
    vfs_file_t *f = in_place ? vfs_open_rw(path) : vfs_open_write(path);
    if (!f) return -1;
    int ok = vfs_seek(f, 0) == 0 && vfs_write(f, b, (uint32_t)len) == (int64_t)len;
    vfs_close(f);
    return ok ? 0 : -1;
}

static void random_bytes(uint8_t *out, int n)
{
    /* timebase jitter + wall clock, mixed through SHA-1 */
    static uint32_t ctr;
    uint8_t pool[64 * 8 + 16], h[20];
    int o = 0;
    while (o < n) {
        int k = 0;
        for (int i = 0; i < 64; i++) {
            uint64_t t;
            __asm__ volatile("mftb %0" : "=r"(t));
            volatile int spin = (int)(t & 63); while (spin--) {}
            memcpy(pool + k, &t, 8); k += 8;
        }
        uint64_t now = (uint64_t)time(NULL); memcpy(pool + k, &now, 8); k += 8;
        ctr++; memcpy(pool + k, &ctr, 4); k += 4;
        memcpy(pool + k, &out, 4); k += 4;
        sha1(pool, k, h);
        int c = n - o < 20 ? n - o : 20;
        memcpy(out + o, h, c); o += c;
    }
}

int rp_dump(const char *path)
{
    uint8_t *b; size_t n;
    if (read_all(RP_REG_PATH, &b, &n)) return -1;
    char *t = malloc(64 * 1024);
    if (!t) { free(b); return -1; }
    int l = rp_dump_buf(b, n, t, 64 * 1024);
    free(b);
    int r = write_all(path, (const uint8_t *)t, l, 0);
    free(t);
    return r;
}

int rp_list(rp_entry_t *out, int max, char *err, int errn)
{
    uint8_t *b; size_t n;
    if (read_all(RP_REG_PATH, &b, &n)) { snprintf(err, errn, "can't read %s", RP_REG_PATH); return -1; }
    int c = rp_parse_buf(b, n, out, max, err, errn);
    free(b);
    return c;
}

int rp_register(const char *nick, const char *backup_dir, rp_entry_t *ent, char *err, int errn)
{
    uint8_t *b, *o; size_t n;
    if (read_all(RP_REG_PATH, &b, &n)) { snprintf(err, errn, "can't read %s", RP_REG_PATH); return -1; }
    uint8_t rnd[38];
    random_bytes(rnd, sizeof(rnd));
    if (rp_register_buf(b, n, nick, rnd, &o, ent, err, errn)) { free(b); return -1; }

    /* backups on the HDD: the very first original is kept forever, plus the one before this change */
    char bp[512];
    vfs_mkdir(backup_dir);
    snprintf(bp, sizeof(bp), "%s/xRegistry.sys.original", backup_dir);
    if (!vfs_exists(bp) && write_all(bp, b, n, 0)) { snprintf(err, errn, "can't write backup %s", bp); free(b); free(o); return -1; }
    snprintf(bp, sizeof(bp), "%s/xRegistry.sys.before_remoteplay", backup_dir);
    if (write_all(bp, b, n, 0)) { snprintf(err, errn, "can't write backup %s", bp); free(b); free(o); return -1; }

    /* same size, written in place (no free space needed on dev_flash2) and read back */
    int wr = write_all(RP_REG_PATH, o, n, 1);
    uint8_t *v = NULL; size_t vn = 0;
    int good = !wr && !read_all(RP_REG_PATH, &v, &vn) && vn == n && !memcmp(v, o, n);
    free(v);
    if (!good) {
        write_all(RP_REG_PATH, b, n, 1);         /* put the original back */
        snprintf(err, errn, "writing the registry failed; the original was restored");
        free(b); free(o);
        return -1;
    }
    free(b); free(o);
    return 0;
}

int rp_load_saved(const char *json_path, rp_entry_t *e)
{
    uint8_t *b; size_t n;
    vfs_file_t *f = vfs_open_read(json_path);
    if (!f) return -1;
    n = (size_t)vfs_size(f);
    if (n > 4096) { vfs_close(f); return -1; }
    b = calloc(1, n + 1);
    vfs_read(f, b, (uint32_t)n); vfs_close(f);
    memset(e, 0, sizeof(*e));
    struct { const char *k; char *dst; int cap; } m[4] = { { "\"nickname\"", e->nick, 64 }, { "\"psp_mac\"", e->mac, 13 }, { "\"psp_id\"", e->id, 33 }, { "\"pkey\"", e->key, 33 } };
    for (int i = 0; i < 4; i++) {
        char *p = strstr((char *)b, m[i].k);
        if (!p) continue;
        p = strchr(p + strlen(m[i].k), '"');
        if (!p) continue;
        p++;
        int j = 0;
        while (*p && *p != '"' && j < m[i].cap - 1) { if (*p == '\\' && p[1]) p++; m[i].dst[j++] = *p++; }
        m[i].dst[j] = 0;
    }
    free(b);
    return strlen(e->id) == 32 && strlen(e->key) == 32 && strlen(e->mac) == 12 ? 0 : -1;
}
#endif
