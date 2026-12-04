#pragma once
#include <stdint.h>
#include "vfs.h"
/* ps3netsrv (PC server used by multiMAN / webMAN) as a VFS backend: ps3net://HOST[:PORT]/path */
const char *netfs_last_error(void);
int  netfs_list(const char *path, vfs_entry_t *out, int max);
int  netfs_stat(const char *path, int *is_dir, uint64_t *size);
int  netfs_mkdir(const char *path);
int  netfs_unlink(const char *path);
int  netfs_rmdir(const char *path);
void *netfs_open(const char *path, int write);          /* 0 read, 1 create/truncate */
int64_t netfs_read(void *h, void *buf, uint32_t len);
int64_t netfs_write(void *h, const void *buf, uint32_t len);
int  netfs_seek(void *h, uint64_t off);
uint64_t netfs_size(void *h);
void netfs_close(void *h);
