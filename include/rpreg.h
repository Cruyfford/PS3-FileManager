#ifndef RPREG_H
#define RPREG_H
/* Remote Play (PREMO) registration in /dev_flash2/etc/xRegistry.sys.
 * Same logic as tools/ps3rp.py in the PS3 Hub repo: strict parse, fill one empty
 * psp01..psp08 slot with a random device id / key / MAC, keep the file size,
 * verify it still parses, back up the original first. */
#include <stdint.h>
#include <stddef.h>

#define RP_REG_PATH "/dev_flash2/etc/xRegistry.sys"

typedef struct {
    int  slot;              /* 1..8 */
    char nick[64];
    char mac[13];           /* 12 hex */
    char id[33];            /* 32 hex */
    char key[33];           /* 32 hex */
} rp_entry_t;

/* parse a registry image (for tests): returns number of registered slots, -1 on error */
int rp_parse_buf(const uint8_t *buf, size_t len, rp_entry_t *out, int max, char *err, int errn);
/* register into an in-memory image; writes the new image to *outbuf (malloc, same length) */
int rp_register_buf(const uint8_t *buf, size_t len, const char *nick, const uint8_t rnd[38],
                    uint8_t **outbuf, rp_entry_t *ent, char *err, int errn);

/* on the console */
int rp_list(rp_entry_t *out, int max, char *err, int errn);                 /* -1 = can't read/parse */
int rp_register(const char *nick, const char *backup_dir, rp_entry_t *ent, char *err, int errn);
int rp_json(const rp_entry_t *e, char *out, int n);
int rp_dump_buf(const uint8_t *buf, size_t len, char *out, int n);         /* premo/remote entries as text */
int rp_dump(const char *path);                           /* ps3rp.json text */
int rp_load_saved(const char *json_path, rp_entry_t *e);                      /* 0 = ok */

#endif
