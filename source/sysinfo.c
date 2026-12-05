/* Read-only PS3 system information for the File Manager's "System Info" screen.
 * Deliberately limited to non-sensitive, read-only values:
 *   - firmware version from /dev_flash/vsh/etc/version.txt (a plain text file)
 *   - CPU / RSX temperature (syscall 383, used by webMAN and most homebrew)
 *   - user memory total/available (syscall 352)
 *   - /dev_hdd0 free space
 *   - whether webMAN answers on localhost:80
 * It never reads kernel memory (LV1/LV2), IDPS/PSID, or any encryption key. */
#include "sysinfo.h"
#include "vfs.h"
#include <stdio.h>
#include <string.h>
#include <ppu-lv2.h>
#include <net/net.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

/* syscall 383: sys_game_get_temperature(dev, &raw) - raw's whole degrees are in the top byte */
static int read_temp(int dev, int *c)
{
    uint32_t raw = 0;
    lv2syscall2(383, (uint64_t)dev, (uint64_t)&raw);
    int rc = (int)p1;
    if (rc != 0) return -1;
    *c = (int)(raw >> 24);
    return 0;
}

typedef struct { uint32_t total, avail; } mem_info_t;

static void read_fw(char *out, int n)
{
    snprintf(out, n, "?");
    vfs_file_t *f = vfs_open_read("/dev_flash/vsh/etc/version.txt");
    if (!f) return;
    char b[512]; int64_t r = vfs_read(f, b, sizeof(b) - 1); vfs_close(f);
    if (r <= 0) return;
    b[r] = 0;
    /* lines look like "release:4.93:..." */
    char *rel = strstr(b, "release:");
    if (!rel) return;
    rel += 8;
    int i = 0;
    while (rel[i] && rel[i] != ':' && rel[i] != '\n' && rel[i] != '\r' && i < n - 1) { out[i] = rel[i]; i++; }
    out[i] = 0;
    if (!i) snprintf(out, n, "?");
}

static int webman_up(void)
{
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(80);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return 0;
    int ok = connect(s, (struct sockaddr *)&a, sizeof(a)) == 0;
    close(s);
    return ok;
}

void sysinfo_read(sysinfo_t *si)
{
    memset(si, 0, sizeof(*si));
    read_fw(si->fw, sizeof(si->fw));

    int cpu = 0, rsx = 0;
    if (read_temp(0, &cpu) == 0 && read_temp(1, &rsx) == 0) {
        si->have_temp = 1; si->cpu_c = cpu; si->rsx_c = rsx;
    }

    mem_info_t mi = { 0, 0 };
    lv2syscall1(352, (uint64_t)&mi);
    if ((int)p1 == 0 && mi.total) { si->have_mem = 1; si->mem_total = mi.total; si->mem_avail = mi.avail; }

    si->hdd_free = vfs_free_space("/dev_hdd0/");
    si->webman = webman_up();
}
