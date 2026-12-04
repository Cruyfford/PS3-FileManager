/* ps3netsrv hosts (the PC server multiMAN / webMAN use) as a VFS backend.
 * Paths: ps3net://HOST[:PORT]/dir/file   - protocol from ps3netsrv's netiso.h (big-endian, = PPU order).
 * Each open file gets its own TCP connection (the server keeps one active file per connection);
 * directory and metadata calls use a short-lived connection. */
#include "vfs_net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef __PPU__
#include <net/net.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#ifndef TCP_NODELAY
#define TCP_NODELAY 1
#endif
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#endif

enum {
    CMD_OPEN_FILE = 0x1224, CMD_READ_FILE_CRITICAL, CMD_READ_CD_2048_CRITICAL, CMD_READ_FILE,
    CMD_CREATE_FILE, CMD_WRITE_FILE, CMD_OPEN_DIR, CMD_READ_DIR_ENTRY, CMD_DELETE_FILE,
    CMD_MKDIR, CMD_RMDIR, CMD_READ_DIR_ENTRY_V2, CMD_STAT_FILE, CMD_GET_DIR_SIZE, CMD_READ_DIR
};

static char lasterr[128];
const char *netfs_last_error(void) { return lasterr; }

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static uint16_t be16(uint16_t v) { return __builtin_bswap16(v); }
static uint32_t be32(uint32_t v) { return __builtin_bswap32(v); }
static uint64_t be64(uint64_t v) { return __builtin_bswap64(v); }
#else
static uint16_t be16(uint16_t v) { return v; }
static uint32_t be32(uint32_t v) { return v; }
static uint64_t be64(uint64_t v) { return v; }
#endif

/* "ps3net://1.2.3.4:38008/a/b" -> host, port, "/a/b" */
static int split(const char *p, char *host, int hn, int *port, char *rest, int rn)
{
    if (strncmp(p, "ps3net://", 9)) return -1;
    p += 9;
    const char *sl = strchr(p, '/');
    int l = sl ? (int)(sl - p) : (int)strlen(p);
    char hp[128]; if (l >= (int)sizeof(hp)) return -1;
    memcpy(hp, p, l); hp[l] = 0;
    *port = 38008;
    char *c = strchr(hp, ':');
    if (c) { *c = 0; *port = atoi(c + 1); }
    snprintf(host, hn, "%s", hp);
    snprintf(rest, rn, "%s", sl && sl[1] ? sl : "/");
    int rl = (int)strlen(rest);
    if (rl > 1 && rest[rl - 1] == '/') rest[rl - 1] = 0;
    return 0;
}

static int conn(const char *host, int port)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) {
        struct hostent *he = gethostbyname(host);
        if (!he) { snprintf(lasterr, sizeof(lasterr), "unknown host %s", host); return -1; }
        memcpy(&a.sin_addr, he->h_addr_list[0], 4);
    }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { snprintf(lasterr, sizeof(lasterr), "socket failed"); return -1; }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    if (connect(s, (struct sockaddr *)&a, sizeof(a)) < 0) {
        snprintf(lasterr, sizeof(lasterr), "can't reach ps3netsrv at %s:%d", host, port);
        close(s); return -1;
    }
    return s;
}

static int sendall(int s, const void *b, int n)
{
    const char *p = b;
    while (n > 0) { int w = send(s, p, n, 0); if (w <= 0) return -1; p += w; n -= w; }
    return 0;
}
static int recvall(int s, void *b, int n)
{
    char *p = b;
    while (n > 0) { int r = recv(s, p, n, 0); if (r <= 0) return -1; p += r; n -= r; }
    return 0;
}

/* 16-byte command: opcode, 16-bit length, then the path */
static int cmd_path(int s, uint16_t op, const char *path)
{
    uint8_t c[16]; memset(c, 0, 16);
    uint16_t o = be16(op), l = be16((uint16_t)strlen(path));
    memcpy(c, &o, 2); memcpy(c + 2, &l, 2);
    if (sendall(s, c, 16)) return -1;
    return sendall(s, path, (int)strlen(path));
}

int netfs_list(const char *path, vfs_entry_t *out, int max)
{
    char host[64], rest[1024]; int port;
    if (split(path, host, sizeof(host), &port, rest, sizeof(rest))) return -1;
    int s = conn(host, port);
    if (s < 0) return -1;
    int n = -1;
    int32_t r;
    if (cmd_path(s, CMD_OPEN_DIR, rest) || recvall(s, &r, 4) || (int32_t)be32(r) != 0) {
        snprintf(lasterr, sizeof(lasterr), "can't open %s", rest); goto out;
    }
    n = 0;
    while (n < max) {
        uint8_t c[16]; memset(c, 0, 16); uint16_t o = be16(CMD_READ_DIR_ENTRY_V2); memcpy(c, &o, 2);
        if (sendall(s, c, 16)) break;
        uint8_t res[35];   /* int64 size, 3x uint64 times, uint16 fn_len, int8 is_dir */
        if (recvall(s, res, 35)) break;
        int64_t fsz; uint16_t fl;
        memcpy(&fsz, res, 8); fsz = (int64_t)be64((uint64_t)fsz);
        memcpy(&fl, res + 32, 2); fl = be16(fl);
        if (fsz == -1) break;
        char nm[512];
        if (fl >= sizeof(nm) || recvall(s, nm, fl)) break;
        nm[fl] = 0;
        snprintf(out[n].name, sizeof(out[n].name), "%s", nm);
        out[n].is_dir = res[34] != 0;
        out[n].size = out[n].is_dir ? 0 : (uint64_t)fsz;
        n++;
    }
out:
    close(s);
    return n;
}

int netfs_stat(const char *path, int *is_dir, uint64_t *size)
{
    char host[64], rest[1024]; int port;
    if (split(path, host, sizeof(host), &port, rest, sizeof(rest))) return -1;
    if (!strcmp(rest, "/")) { if (is_dir) *is_dir = 1; if (size) *size = 0; return 0; }
    int s = conn(host, port);
    if (s < 0) return -1;
    uint8_t res[33];
    int rc = -1;
    if (!cmd_path(s, CMD_STAT_FILE, rest) && !recvall(s, res, 33)) {
        int64_t fsz; memcpy(&fsz, res, 8); fsz = (int64_t)be64((uint64_t)fsz);
        if (fsz != -1) { if (is_dir) *is_dir = res[32] != 0; if (size) *size = res[32] ? 0 : (uint64_t)fsz; rc = 0; }
    }
    close(s);
    return rc;
}

static int simple(const char *path, uint16_t op)
{
    char host[64], rest[1024]; int port;
    if (split(path, host, sizeof(host), &port, rest, sizeof(rest))) return -1;
    int s = conn(host, port);
    if (s < 0) return -1;
    int32_t r = -1;
    int rc = cmd_path(s, op, rest) || recvall(s, &r, 4) ? -1 : ((int32_t)be32(r) == 0 ? 0 : -1);
    close(s);
    return rc;
}
int netfs_mkdir(const char *path) { return simple(path, CMD_MKDIR); }
int netfs_unlink(const char *path) { return simple(path, CMD_DELETE_FILE); }
int netfs_rmdir(const char *path) { return simple(path, CMD_RMDIR); }

typedef struct { int s, write; uint64_t size, pos; } nfile_t;

void *netfs_open(const char *path, int write)
{
    char host[64], rest[1024]; int port;
    if (split(path, host, sizeof(host), &port, rest, sizeof(rest))) return NULL;
    if (write == 2) { snprintf(lasterr, sizeof(lasterr), "ps3netsrv can't update files in place"); return NULL; }
    int s = conn(host, port);
    if (s < 0) return NULL;
    nfile_t *f = calloc(1, sizeof(*f));
    f->s = s; f->write = write;
    if (write) {
        int32_t r;
        if (cmd_path(s, CMD_CREATE_FILE, rest) || recvall(s, &r, 4) || (int32_t)be32(r) != 0) goto fail;
    } else {
        uint8_t res[16];
        if (cmd_path(s, CMD_OPEN_FILE, rest) || recvall(s, res, 16)) goto fail;
        int64_t fsz; memcpy(&fsz, res, 8); fsz = (int64_t)be64((uint64_t)fsz);
        if (fsz < 0) goto fail;
        f->size = (uint64_t)fsz;
    }
    return f;
fail:
    snprintf(lasterr, sizeof(lasterr), "can't open %s", rest);
    close(s); free(f);
    return NULL;
}

int64_t netfs_read(void *h, void *buf, uint32_t len)
{
    nfile_t *f = h;
    if (f->pos >= f->size) return 0;
    if (len > f->size - f->pos) len = (uint32_t)(f->size - f->pos);
    uint32_t done = 0;
    while (done < len) {
        uint32_t chunk = len - done > 0x20000 ? 0x20000 : len - done;   /* within the server's buffer */
        uint8_t c[16]; memset(c, 0, 16);
        uint16_t o = be16(CMD_READ_FILE); uint32_t nb = be32(chunk); uint64_t off = be64(f->pos);
        memcpy(c, &o, 2); memcpy(c + 4, &nb, 4); memcpy(c + 8, &off, 8);
        int32_t got;
        if (sendall(f->s, c, 16) || recvall(f->s, &got, 4)) return done ? (int64_t)done : -1;
        got = (int32_t)be32((uint32_t)got);
        if (got <= 0) break;
        if (recvall(f->s, (uint8_t *)buf + done, got)) return -1;
        done += got; f->pos += got;
        if ((uint32_t)got < chunk) break;
    }
    return done;
}

int64_t netfs_write(void *h, const void *buf, uint32_t len)
{
    nfile_t *f = h;
    uint32_t done = 0;
    while (done < len) {
        uint32_t chunk = len - done > 0x20000 ? 0x20000 : len - done;
        uint8_t c[16]; memset(c, 0, 16);
        uint16_t o = be16(CMD_WRITE_FILE); uint32_t nb = be32(chunk);
        memcpy(c, &o, 2); memcpy(c + 4, &nb, 4);
        int32_t w;
        if (sendall(f->s, c, 16) || sendall(f->s, (const uint8_t *)buf + done, chunk) || recvall(f->s, &w, 4)) return -1;
        if ((int32_t)be32((uint32_t)w) != (int32_t)chunk) return -1;
        done += chunk; f->pos += chunk;
    }
    return done;
}

int netfs_seek(void *h, uint64_t off) { nfile_t *f = h; if (f->write && off != f->pos) return -1; f->pos = off; return 0; }
uint64_t netfs_size(void *h) { nfile_t *f = h; return f->write ? f->pos : f->size; }
void netfs_close(void *h) { nfile_t *f = h; if (!f) return; close(f->s); free(f); }
