/* Serial -> game title lookup using niemasd/GameDB release JSON.
 * The whole DB for a system is downloaded once and cached under APP_DIR, then searched locally. */
#include "gamedb.h"
#include "vfs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef GAMEDB_HOST_TEST
#include <curl/curl.h>
#endif

#define GDB_DIR "/dev_hdd0/game/CRPK00001/USRDIR"

static const char *db_url(int type)
{
    switch (type) {
    case DISC_PS2: return "https://github.com/niemasd/GameDB-PS2/releases/latest/download/PS2.titles.json";
    case DISC_PS3: return "https://github.com/niemasd/GameDB-PS3/releases/latest/download/PS3.titles.json";
    default: return NULL;
    }
}
static const char *db_cache(int type)
{
    switch (type) {
    case DISC_PS2: return GDB_DIR "/ps2titles.json";
    case DISC_PS3: return GDB_DIR "/ps3titles.json";
    default: return NULL;
    }
}

#ifndef GAMEDB_HOST_TEST
static size_t wr_file(void *ptr, size_t sz, size_t nm, void *ud)
{
    return vfs_write((vfs_file_t *)ud, ptr, (uint32_t)(sz * nm)) == (int64_t)(sz * nm) ? sz * nm : 0;
}

static int download_db(int type)
{
    const char *url = db_url(type), *cache = db_cache(type);
    if (!url || !cache) return 0;
    vfs_file_t *f = vfs_open_write(cache);
    if (!f) return 0;
    CURL *c = curl_easy_init();
    if (!c) { vfs_close(f); return 0; }
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, wr_file);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, "PS3-FileManager/1.0");
    int ok = curl_easy_perform(c) == CURLE_OK;
    long code = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
    curl_easy_cleanup(c);
    vfs_close(f);
    if (!ok || code != 200) { vfs_unlink(cache); return 0; }
    return 1;
}
#else
static int download_db(int type) { (void)type; return 0; }
#endif

/* search cached JSON text for "<id>": "title" */
static int search_cache(const char *cache, const char *id, char *out, int n)
{
    vfs_file_t *f = vfs_open_read(cache);
    if (!f) return 0;
    uint64_t sz = vfs_size(f);
    if (sz < 16 || sz > 16 * 1024 * 1024) { vfs_close(f); return 0; }
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { vfs_close(f); return 0; }
    int64_t r = vfs_read(f, buf, (uint32_t)sz);
    vfs_close(f);
    if (r <= 0) { free(buf); return 0; }
    buf[r] = 0;

    char needle[40];
    snprintf(needle, sizeof(needle), "\"%s\"", id);
    char *p = strstr(buf, needle);
    int ok = 0;
    if (p) {
        p += strlen(needle);
        while (*p == ' ' || *p == ':') p++;
        if (*p == '"') {
            p++;
            int i = 0;
            while (*p && *p != '"' && i < n - 1) {
                if (*p == '\\' && p[1]) p++;   /* unescape */
                out[i++] = *p++;
            }
            out[i] = 0;
            ok = i > 0;
        }
    }
    free(buf);
    return ok;
}

int gamedb_title(int type, const char *id, char *out, int n)
{
    const char *cache = db_cache(type);
    if (!cache || !id || !id[0]) return 0;
    if (search_cache(cache, id, out, n)) return 1;
    if (!download_db(type)) return 0;
    return search_cache(cache, id, out, n);
}
