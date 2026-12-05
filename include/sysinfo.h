#ifndef SYSINFO_H
#define SYSINFO_H
#include <stdint.h>

/* Read-only system information. No sensitive data: no IDPS/PSID, no keys, no kernel memory. */
typedef struct {
    char  fw[32];            /* firmware version, e.g. "4.93" ("?" if unknown) */
    int   have_temp;
    int   cpu_c, rsx_c;      /* temperatures in Celsius */
    int   have_mem;
    uint32_t mem_total, mem_avail;   /* user memory, bytes */
    uint64_t hdd_free;       /* /dev_hdd0 free bytes */
    int   webman;            /* 1 = webMAN reachable on localhost:80 */
} sysinfo_t;

void sysinfo_read(sysinfo_t *si);

#endif
