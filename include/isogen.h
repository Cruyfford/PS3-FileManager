#ifndef ISOGEN_H
#define ISOGEN_H
#include <stdint.h>
#include "vfs.h"

typedef int (*isogen_write_fn)(void *ctx, const uint8_t *buf, uint32_t len);   /* 0 = ok */

/* Build a plain ISO9660 image of the folder tree at root (e.g. /dev_ps2disc) and stream it to wr.
   total receives the image size before any data is written. 0 = ok. */
int isogen_build(const char *root, const char *volid, isogen_write_fn wr, void *ctx,
                 volatile int *cancel, void (*prog)(uint64_t), uint64_t *total, char *err, int en);

#endif
